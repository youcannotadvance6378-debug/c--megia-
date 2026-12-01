/* Frame Tap U: muestra en la Wii U el video de una Switch con Switch Frame Tap.
 * Version 0.1: solo video. SPDX-License-Identifier: GPL-3.0-or-later */
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <coreinit/energysaver.h>
#include <coreinit/mutex.h>
#include <coreinit/thread.h>
#include <coreinit/time.h>
#include <vpad/input.h>
#include <whb/gfx.h>
#include <whb/log.h>
#include <whb/log_udp.h>
#include <whb/proc.h>
#include <whb/sdcard.h>

#include "font.h"
#include "sft.h"
#include "video.h"

#define VERSION     "0.1"
#define STACK_SIZE  (128 * 1024)

static int ip[4] = { 192, 168, 1, 100 };
static char ip_text[16];
static volatile bool stop_flag, thread_done;
static OSThread thread;
static uint8_t *thread_stack;
static uint8_t *packet_buf;

static OSMutex status_lock;
static char status_text[512];
static volatile uint32_t status_version;

static void set_status(const char *text)
{
    OSLockMutex(&status_lock);
    if (strcmp(status_text, text) != 0) {
        snprintf(status_text, sizeof(status_text), "%s", text);
        status_version++;
    }
    OSUnlockMutex(&status_lock);
}

static const char *receive_loop(int fd)
{
    uint8_t raw[SFT_HEADER_SIZE];
    OSTime last_request = OSGetTime();

    if (sft_request_keyframe(fd) != 0) return "No se pudo enviar a la Switch";

    while (!stop_flag) {
        sft_header_t h;
        if (sft_read(fd, raw, sizeof(raw), true, &stop_flag)) return "Se perdio la conexion";
        sft_kind_t kind = sft_parse_header(raw, &h);
        if (kind == SFT_BAD) return "Paquete no valido o demasiado grande.\nUsa 720p en la Switch.";
        if (kind == SFT_EMPTY) continue;
        if (sft_read(fd, packet_buf, h.length, false, &stop_flag)) return "Se perdio la conexion";

        if (kind == SFT_STATUS) {
            /* motivo (4 + 4), titulo (64), detalle (120) */
            char msg[200] = "La Switch no esta enviando imagen";
            if (h.length >= 192) snprintf(msg, sizeof(msg), "%.63s\n%.119s", packet_buf + 8, packet_buf + 72);
            unsigned reason = packet_buf[4] | packet_buf[5] | packet_buf[6] | packet_buf[7];
            if (reason != 0) { video_hide(); set_status(msg); }
        } else if (kind == SFT_VIDEO) {
            int r = video_decode(packet_buf, h.length, (h.flags & SFT_F_KEY) != 0, h.width, h.height);
            if (r == -2) return "No se pudo iniciar el decodificador de video";
            if (r == -1 && OSTicksToMilliseconds(OSGetTime() - last_request) > 500) {
                if (sft_request_keyframe(fd) != 0) return "Se perdio la conexion";
                last_request = OSGetTime();
            }
        }
        /* SFT_AUDIO: se descarta en la version 0.1 */
    }
    return "Desconectado";
}

static int stream_thread(int argc, void *argv)
{
    (void)argc; (void)argv;
    video_reset();
    set_status("Conectando...");
    int fd = sft_connect(ip_text, SFT_PORT, 5000, &stop_flag);
    if (fd < 0) {
        set_status("No se pudo conectar.\nRevisa la IP y que Connection este en Network.");
    } else {
        set_status("Conectado. Abre un juego en la Switch.");
        const char *why = receive_loop(fd);
        sft_close(fd);
        video_hide();
        set_status(why);
    }
    thread_done = true;
    return 0;
}

static bool start_stream(void)
{
    snprintf(ip_text, sizeof(ip_text), "%d.%d.%d.%d", ip[0], ip[1], ip[2], ip[3]);
    stop_flag = thread_done = false;
    if (!OSCreateThread(&thread, stream_thread, 0, NULL, thread_stack + STACK_SIZE, STACK_SIZE,
                        15, OS_THREAD_ATTRIB_AFFINITY_CPU0))
        return false;
    OSResumeThread(&thread);
    return true;
}

static void config_path(char *out, size_t n, const char *file)
{
    snprintf(out, n, "%s/wiiu/apps/frametap%s", WHBGetSdCardMountPath(), file);
}

static void load_ip(void)
{
    char path[256];
    config_path(path, sizeof(path), "/ip.txt");
    FILE *f = fopen(path, "r");
    if (!f) return;
    int v[4];
    if (fscanf(f, "%d.%d.%d.%d", &v[0], &v[1], &v[2], &v[3]) == 4) {
        bool ok = true;
        for (int i = 0; i < 4; i++) ok = ok && v[i] >= 0 && v[i] <= 255;
        if (ok) memcpy(ip, v, sizeof(ip));
    }
    fclose(f);
}

static void save_ip(void)
{
    char path[256];
    config_path(path, sizeof(path), "");
    mkdir(path, 0777);
    config_path(path, sizeof(path), "/ip.txt");
    FILE *f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "%d.%d.%d.%d\n", ip[0], ip[1], ip[2], ip[3]);
    fclose(f);
}

static void draw_menu(int selected, bool streaming)
{
    char line[64], status[sizeof(status_text)];
    OSLockMutex(&status_lock);
    memcpy(status, status_text, sizeof(status));
    OSUnlockMutex(&status_lock);

    Font_Clear();
    Font_SetColor(255, 255, 255, 255);
    Font_SetSize(60);
    Font_Print(80, 120, "Frame Tap U " VERSION " (solo video)");

    int n = 0;
    for (int i = 0; i < 4; i++)
        n += snprintf(line + n, sizeof(line) - n, (i == selected && !streaming) ? "[%d]%s" : " %d %s",
                      ip[i], i < 3 ? "." : "");
    Font_SetSize(80);
    Font_Print(80, 330, line);

    Font_SetSize(45);
    Font_Print(80, 480, streaming ? "B: desconectar"
        : "Cruceta izq/der: elegir   arriba/abajo: +1/-1\nL/R: -10/+10   A: conectar   HOME: salir");
    Font_SetColor(120, 255, 120, 255);
    Font_Print(80, 700, status);
}

int main(void)
{
    WHBProcInit();
    WHBLogUdpInit();
    WHBGfxInit();
    OSInitMutex(&status_lock);

    bool sd = WHBMountSdCard();
    if (sd) load_ip();

    thread_stack = memalign(16, STACK_SIZE);
    packet_buf = memalign(0x400, SFT_MAX_VIDEO + 64);
    bool ready = video_init() == 0 && thread_stack && packet_buf;
    Font_Init();
    set_status(ready ? "Escribe la IP de tu Switch" : "Error al iniciar: memoria o video");

    uint32_t dim_was = 0, apd_was = 0;
    IMIsDimEnabled(&dim_was);
    IMIsAPDEnabled(&apd_was);

    int selected = 3;
    bool streaming = false, redraw = true;
    uint32_t seen_version = 0;

    while (WHBProcIsRunning()) {
        VPADStatus pad;
        VPADReadError err;
        uint32_t down = 0;
        if (VPADRead(VPAD_CHAN_0, &pad, 1, &err) == 1 && err == VPAD_READ_SUCCESS) down = pad.trigger;

        if (streaming) {
            if (down & VPAD_BUTTON_B) stop_flag = true;
            if (thread_done) {
                OSJoinThread(&thread, NULL);
                streaming = false;
                redraw = true;
                if (dim_was) IMEnableDim();
                if (apd_was) IMEnableAPD();
            }
        } else if (ready) {
            int delta = 0;
            if (down & VPAD_BUTTON_LEFT)  { selected = (selected + 3) % 4; redraw = true; }
            if (down & VPAD_BUTTON_RIGHT) { selected = (selected + 1) % 4; redraw = true; }
            if (down & VPAD_BUTTON_UP)   delta += 1;
            if (down & VPAD_BUTTON_DOWN) delta -= 1;
            if (down & VPAD_BUTTON_R)    delta += 10;
            if (down & VPAD_BUTTON_L)    delta -= 10;
            if (delta) { ip[selected] = (ip[selected] + delta + 256) % 256; redraw = true; }
            if (down & VPAD_BUTTON_A) {
                if (sd) save_ip();
                streaming = start_stream();
                if (streaming) { IMDisableDim(); IMDisableAPD(); }
                redraw = true;
            }
        }

        if (streaming && video_has_picture()) {
            if (!video_draw()) OSSleepTicks(OSMillisecondsToTicks(2));
            redraw = true;      /* al perder la imagen, volver a pintar el texto */
        } else {
            if (redraw || status_version != seen_version) {
                seen_version = status_version;
                draw_menu(selected, streaming);
                redraw = false;
            }
            Font_Draw_TVDRC();
        }
    }

    if (streaming) {
        stop_flag = true;
        OSJoinThread(&thread, NULL);
    }
    if (dim_was) IMEnableDim();
    if (apd_was) IMEnableAPD();

    Font_Deinit();
    video_shutdown();
    free(packet_buf);
    free(thread_stack);
    if (sd) WHBUnmountSdCard();
    WHBGfxShutdown();
    WHBLogUdpDeinit();
    WHBProcShutdown();
    return 0;
}
