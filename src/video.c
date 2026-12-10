/* Decodificador H.264 por hardware y salida en TV + GamePad.
 * Basado en src/wiiu/decode.c y wiiu.c de Moonlight Wii U (GaryOderNichts y
 * colaboradores, GPL-3.0). SPDX-License-Identifier: GPL-3.0-or-later */
#include "video.h"

#include <malloc.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include <coreinit/cache.h>
#include <coreinit/mutex.h>
#include <gx2/draw.h>
#include <gx2/event.h>
#include <gx2/mem.h>
#include <gx2/registers.h>
#include <gx2/utils.h>
#include <h264/decode.h>
#include <whb/gfx.h>
#include <whb/log.h>

#include "shaders/display.h"

#define DEC_MEM_SIZE   (0x2200000 + 0x3ff + 0x480000)   /* hasta nivel 4.2 */
#define ALIGNMENT      0x400
/* 3: el ultimo (referencia del decodificador), el que se dibuja y uno libre */
#define NUM_FRAMES     3
#define ALIGN_UP(v, a) (((v) + (a) - 1) & ~((a) - 1))
#define ATTRIB_SIZE    (16 * sizeof(float))
#define ATTRIB_STRIDE  (4 * sizeof(float))

typedef struct { GX2Texture y, uv; } frame_t;

static void *dec_mem;
static bool dec_open;
static bool need_key = true;
static frame_t frames[NUM_FRAMES];
static uint32_t cur_w, cur_h;

static OSMutex index_lock;   /* latest, drawing, serial */
static OSMutex draw_lock;    /* vida de las texturas */
static int latest = -1, drawing = -1;
static uint32_t serial, drawn_serial;

static WHBGfxShaderGroup shader;
static GX2Sampler sampler;
static float *tv_attribs, *drc_attribs;
static float tv_scale[2], drc_scale[2];

static void output_callback(H264DecodeOutput *out) { (void)out; }

static void set_quad(float *a, float w, float h, float vmax)
{
    const float q[16] = { 0, 0, 0, 0,   w, 0, 1, 0,   w, h, 1, vmax,   0, h, 0, vmax };
    memcpy(a, q, sizeof(q));
    DCFlushRange(a, ATTRIB_SIZE);
}

static void set_blend(void)
{
    GX2SetColorControl(GX2_LOGIC_OP_COPY, 0xFF, FALSE, TRUE);
    GX2SetBlendControl(GX2_RENDER_TARGET_0,
        GX2_BLEND_MODE_SRC_ALPHA, GX2_BLEND_MODE_INV_SRC_ALPHA, GX2_BLEND_COMBINE_MODE_ADD,
        TRUE, GX2_BLEND_MODE_ONE, GX2_BLEND_MODE_INV_SRC_ALPHA, GX2_BLEND_COMBINE_MODE_ADD);
    GX2SetDepthOnlyControl(FALSE, FALSE, GX2_COMPARE_FUNC_ALWAYS);
}

int video_init(void)
{
    OSInitMutex(&index_lock);
    OSInitMutex(&draw_lock);

    WHBGfxBeginRenderTV();  set_blend();
    WHBGfxBeginRenderDRC(); set_blend();

    if (!WHBGfxLoadGFDShaderGroup(&shader, 0, display_gsh)) return -1;
    WHBGfxInitShaderAttribute(&shader, "in_pos", 0, 0, GX2_ATTRIB_FORMAT_FLOAT_32_32);
    WHBGfxInitShaderAttribute(&shader, "in_texCoord", 0, 8, GX2_ATTRIB_FORMAT_FLOAT_32_32);
    if (!WHBGfxInitFetchShader(&shader)) return -1;
    GX2InitSampler(&sampler, GX2_TEX_CLAMP_MODE_CLAMP, GX2_TEX_XY_FILTER_MODE_LINEAR);

    tv_attribs  = memalign(GX2_VERTEX_BUFFER_ALIGNMENT, ATTRIB_SIZE);
    drc_attribs = memalign(GX2_VERTEX_BUFFER_ALIGNMENT, ATTRIB_SIZE);
    dec_mem     = memalign(ALIGNMENT, DEC_MEM_SIZE);
    if (!tv_attribs || !drc_attribs || !dec_mem) return -1;

    GX2ColorBuffer *tv = WHBGfxGetTVColourBuffer(), *drc = WHBGfxGetDRCColourBuffer();
    tv_scale[0] = 1.0f / tv->surface.width;   tv_scale[1] = 1.0f / tv->surface.height;
    drc_scale[0] = 1.0f / drc->surface.width; drc_scale[1] = 1.0f / drc->surface.height;
    return H264DECCheckMemSegmentation(dec_mem, DEC_MEM_SIZE) == 0 ? 0 : -1;
}

static void close_decoder(void)
{
    if (!dec_open) return;
    H264DECFlush(dec_mem);
    H264DECEnd(dec_mem);
    H264DECClose(dec_mem);
    dec_open = false;
}

static int open_decoder(void)
{
    if (H264DECInitParam(DEC_MEM_SIZE, dec_mem) != 0) return -1;
    if (H264DECSetParam_FPTR_OUTPUT(dec_mem, output_callback) != 0) return -1;
    if (H264DECSetParam_OUTPUT_PER_FRAME(dec_mem, 1) != 0) return -1;
    if (H264DECOpen(dec_mem) != 0) return -1;
    if (H264DECBegin(dec_mem) != 0) { H264DECClose(dec_mem); return -1; }
    dec_open = true;
    need_key = true;
    return 0;
}

static void free_frames(void)
{
    for (int i = 0; i < NUM_FRAMES; i++) {
        free(frames[i].y.surface.image);
        memset(&frames[i], 0, sizeof(frames[i]));
    }
    cur_w = cur_h = 0;
}

static void init_plane(GX2Texture *t, uint32_t w, uint32_t h, GX2SurfaceFormat fmt, uint32_t comp)
{
    memset(t, 0, sizeof(*t));
    t->surface.dim = GX2_SURFACE_DIM_TEXTURE_2D;
    t->surface.use = GX2_SURFACE_USE_TEXTURE;
    t->surface.format = fmt;
    t->surface.tileMode = GX2_TILE_MODE_LINEAR_ALIGNED;
    t->surface.depth = 1;
    t->surface.width = w;
    t->surface.height = h;
    t->surface.mipLevels = 1;
    t->viewNumSlices = 1;
    t->viewNumMips = 1;
    t->compMap = comp;
    GX2CalcSurfaceSizeAndAlignment(&t->surface);
    GX2InitTextureRegs(t);
}

/* NV12: pitch multiplo de 256, alto multiplo de 16 */
static int alloc_frames(uint32_t w, uint32_t h)
{
    uint32_t coded_w = ALIGN_UP(w, 16), coded_h = ALIGN_UP(h, 16);
    uint32_t bytes = ALIGN_UP(coded_w, 256) * coded_h * 3 / 2;

    for (int i = 0; i < NUM_FRAMES; i++) {
        frame_t *f = &frames[i];
        init_plane(&f->y, coded_w, coded_h, GX2_SURFACE_FORMAT_UNORM_R8,
                   GX2_COMP_MAP(GX2_SQ_SEL_R, GX2_SQ_SEL_0, GX2_SQ_SEL_0, GX2_SQ_SEL_1));
        init_plane(&f->uv, coded_w / 2, coded_h / 2, GX2_SURFACE_FORMAT_UNORM_R8_G8,
                   GX2_COMP_MAP(GX2_SQ_SEL_R, GX2_SQ_SEL_G, GX2_SQ_SEL_0, GX2_SQ_SEL_1));
        uint8_t *image = memalign(ALIGNMENT, bytes);
        if (!image) return -1;
        memset(image, 0, bytes);
        DCFlushRange(image, bytes);
        f->y.surface.image = image;
        f->uv.surface.image = image + f->y.surface.imageSize;
        if (H264DECCheckMemSegmentation(image, bytes) != 0) return -1;
    }

    /* las filas de relleno (1088 en 1080p) quedan fuera de la imagen */
    float vmax = (float)h / (float)coded_h;
    GX2ColorBuffer *tv = WHBGfxGetTVColourBuffer(), *drc = WHBGfxGetDRCColourBuffer();
    set_quad(tv_attribs, tv->surface.width, tv->surface.height, vmax);
    set_quad(drc_attribs, drc->surface.width, drc->surface.height, vmax);
    cur_w = w;
    cur_h = h;
    return 0;
}

void video_hide(void)
{
    OSLockMutex(&index_lock);
    latest = -1;
    OSUnlockMutex(&index_lock);
    need_key = true;
}

void video_reset(void)
{
    video_hide();
    OSLockMutex(&draw_lock);
    close_decoder();
    free_frames();
    serial = drawn_serial = 0;
    OSUnlockMutex(&draw_lock);
}

int video_decode(uint8_t *data, uint32_t len, bool keyframe, uint32_t w, uint32_t h)
{
    if (w != cur_w || h != cur_h) {
        if (!keyframe) return -1;
        video_reset();
        OSLockMutex(&draw_lock);
        int r = alloc_frames(w, h);
        if (r == 0) r = open_decoder();
        if (r != 0) free_frames();
        OSUnlockMutex(&draw_lock);
        if (r != 0) return -2;
    }
    if (need_key && !keyframe) return -1;

    OSLockMutex(&index_lock);
    int target = 0;
    while (target == latest || target == drawing) target++;
    OSUnlockMutex(&index_lock);

    int res = H264DECSetBitstream(dec_mem, data, len, 0);
    if (res == 0) {
        res = H264DECExecute(dec_mem, frames[target].y.surface.image);
        if ((res & ~0xff) == 0) res = 0;
    }
    if (res != 0) {
        WHBLogPrintf("h264: error 0x%08X", res);
        need_key = true;
        return -1;
    }
    need_key = false;

    OSLockMutex(&index_lock);
    latest = target;
    serial++;
    OSUnlockMutex(&index_lock);
    return 0;
}

bool video_has_picture(void)
{
    OSLockMutex(&index_lock);
    bool r = latest >= 0;
    OSUnlockMutex(&index_lock);
    return r;
}

static void draw_quad(frame_t *f, float *attribs, float *scale)
{
    GX2SetPixelTexture(&f->y, 0);
    GX2SetPixelTexture(&f->uv, 1);
    GX2SetPixelSampler(&sampler, 0);
    GX2SetPixelSampler(&sampler, 1);
    GX2SetFetchShader(&shader.fetchShader);
    GX2SetVertexShader(shader.vertexShader);
    GX2SetPixelShader(shader.pixelShader);
    GX2SetVertexUniformReg(0, 2, scale);
    GX2SetAttribBuffer(0, ATTRIB_SIZE, ATTRIB_STRIDE, attribs);
    GX2DrawEx(GX2_PRIMITIVE_MODE_QUADS, 4, 0, 1);
}

bool video_draw(bool force, void (*overlay)(void))
{
    OSLockMutex(&draw_lock);
    OSLockMutex(&index_lock);
    bool fresh = latest >= 0 && serial != drawn_serial;
    int i = (fresh || force) ? latest : -1;
    if (i >= 0) { drawing = i; drawn_serial = serial; }
    OSUnlockMutex(&index_lock);

    if (i >= 0) {
        GX2Invalidate(GX2_INVALIDATE_MODE_TEXTURE, frames[i].y.surface.image,
                      frames[i].y.surface.imageSize + frames[i].uv.surface.imageSize);
        GX2Invalidate(GX2_INVALIDATE_MODE_ATTRIBUTE_BUFFER, tv_attribs, ATTRIB_SIZE);
        GX2Invalidate(GX2_INVALIDATE_MODE_ATTRIBUTE_BUFFER, drc_attribs, ATTRIB_SIZE);
        WHBGfxBeginRender();
        WHBGfxBeginRenderTV();
        WHBGfxClearColor(0, 0, 0, 1);
        draw_quad(&frames[i], tv_attribs, tv_scale);
        if (overlay) overlay();
        WHBGfxFinishRenderTV();
        WHBGfxBeginRenderDRC();
        WHBGfxClearColor(0, 0, 0, 1);
        draw_quad(&frames[i], drc_attribs, drc_scale);
        if (overlay) overlay();
        WHBGfxFinishRenderDRC();
        WHBGfxFinishRender();
        GX2DrawDone();   /* la GPU ya no lee la textura */
        OSLockMutex(&index_lock);
        drawing = -1;
        OSUnlockMutex(&index_lock);
    }
    OSUnlockMutex(&draw_lock);
    return i >= 0 && fresh;
}

extern void trace(const char *what);

void video_shutdown(void)
{
    /* Sin llamadas a GX2 aqui: tras HOME el sistema ya quito la GPU a la app y esperarla cuelga la consola. */
    trace("video: ocultar");
    video_hide();
    trace("video: cerrar decodificador");
    OSLockMutex(&draw_lock);
    close_decoder();
    trace("video: liberar cuadros");
    free_frames();
    serial = drawn_serial = 0;
    OSUnlockMutex(&draw_lock);
    trace("video: memoria");
    free(dec_mem);
    free(tv_attribs);
    free(drc_attribs);
    trace("video: shaders");
    WHBGfxFreeShaderGroup(&shader);
}
