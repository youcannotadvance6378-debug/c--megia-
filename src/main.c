/* Frame Tap U: muestra en la Wii U el video de una Switch con Switch Frame Tap.
 * Version 0.4: video y audio, con medidor. SPDX-License-Identifier: GPL-3.0-or-later */
#include <malloc.h>
#include <stdarg.h>
static void ensure_audio(void);
void trace(const char *what);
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

#include "audio.h"
#include "font.h"
#include "net.h"
#include "pad.h"
#include "queue.h"
#include "sft.h"
#include "stats.h"
#include "video.h"

#define VERSION     "0.5.6"
#define STACK_SIZE  (128 * 1024)

static int ip[4] = { 192, 168, 1, 100 };
static int net_mode = NET_512K;
static char ip_text[16];
static volatile bool stop_flag, thread_done;
static OSThread thread;
static uint8_t *thread_stack;
static queue_t queue;
static OSThread decoder_thread;
static uint8_t *decoder_stack;
static volatile bool want_key, decoder_failed;
static bool app_mode;      /* true: los botones son de la app; false: van a la Switch si ella lo acepta */
static OSMutex stats_lock;
static volatile uint32_t cur_w, cur_h;   /* ultima resolucion recibida */
static stats_t stats;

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

enum { ITEM_END, ITEM_VIDEO, ITEM_STATUS };

#define STAT(...) do { OSLockMutex(&stats_lock); __VA_ARGS__; OSUnlockMutex(&stats_lock); } while (0)

static uint32_t since_us(OSTime t0) { return (uint32_t)OSTicksToMicroseconds(OSGetTime() - t0); }

static void show_console_status(const uint8_t *data, uint32_t length)
{
    /* motivo (4 + 4), titulo (64), detalle (120) */
    char msg[200] = "La Switch no esta enviando imagen";
    if (length >= 192) snprintf(msg, sizeof(msg), "%.63s\n%.119s", data + 8, data + 72);
    if (data[4] | data[5] | data[6] | data[7]) {
        video_hide();
        set_status(msg);
    }
}

static int decoder_main(int argc, void *argv)
{
    (void)argc; (void)argv;
    for (;;) {
        slot_t *s = queue_read_begin(&queue);
        int kind = s->kind;
        if (kind == ITEM_STATUS) {
            show_console_status(s->data, s->length);
        } else if (kind == ITEM_VIDEO && !decoder_failed) {
            OSTime t0 = OSGetTime();
            int r = video_decode(s->data, s->length, (s->flags & SFT_F_KEY) != 0, s->width, s->height);
            uint32_t us = since_us(t0);
            if (r == 0) {
                STAT(stats.decoded++; stats.decode_us_sum += us;
                     if (us > stats.decode_us_max) stats.decode_us_max = us);
            } else if (r == -1) {
                want_key = true;
            } else {
                decoder_failed = true;   /* seguir vaciando la cola */
            }
        }
        queue_read_end(&queue);
        if (kind == ITEM_END) return 0;
    }
}

/* Cada paquete se recibe directamente en un hueco de la cola. Un hueco que no
 * se publica (audio, paquete vacio) se vuelve a usar: por eso se conserva. */
static void config_path(char *out, size_t n, const char *file);
static void log_header(const char *why, const uint8_t raw[SFT_HEADER_SIZE]);

static const char *receive_loop(int fd, slot_t **held)
{
    uint8_t raw[SFT_HEADER_SIZE];
    OSTime last_request = OSGetTime();

    if (sft_request_keyframe(fd) != 0) return "No se pudo enviar a la Switch";

    while (!stop_flag) {
        if (decoder_failed) return "No se pudo iniciar el decodificador de video";
        if (want_key && OSTicksToMilliseconds(OSGetTime() - last_request) > 500) {
            if (sft_request_keyframe(fd) != 0) return "Se perdio la conexion";
            want_key = false;
            last_request = OSGetTime();
            STAT(stats.key_requests++);
        }

        sft_header_t h;
        if (sft_read(fd, raw, sizeof(raw), true, &stop_flag)) return stop_flag ? "Desconectado" : "Se perdio la conexion";
        sft_kind_t kind = sft_parse_header(raw, &h);
        if (kind == SFT_BAD) {                       /* flujo desfasado: se busca la siguiente cabecera */
            log_header("BAD", raw);
            for (int tries = 0; kind == SFT_BAD && tries < 64; tries++) {
                if (sft_resync(fd, raw, &stop_flag)) return stop_flag ? "Desconectado" : "Se perdio la conexion";
                kind = sft_parse_header(raw, &h);
            }
            if (kind == SFT_BAD) return "Paquete no valido (la cabecera queda en error.txt, en la SD).";
            log_header("RESYNC", raw);
            want_key = true;
        }
        pad_set_accepts(h.input);
        if (kind == SFT_EMPTY) continue;

        if (!*held) {
            OSTime t0 = OSGetTime();
            *held = queue_write_begin(&queue);
            uint32_t us = since_us(t0);
            STAT(stats.queue_wait_us += us);
        }
        slot_t *s = *held;
        if (kind == SFT_SKIP) {                      /* algo que no se entiende o no cabe: se descarta y se sigue */
            log_header("SKIP", raw);
            if (h.flags & SFT_F_VIDEO) want_key = true;
            for (uint32_t left = h.length; left; ) {
                uint32_t n = left > 65536 ? 65536 : left;
                if (sft_read(fd, s->data, n, false, &stop_flag)) return stop_flag ? "Desconectado" : "Se perdio la conexion";
                left -= n;
            }
            continue;
        }
        if (sft_read(fd, s->data, h.length, false, &stop_flag)) return stop_flag ? "Desconectado" : "Se perdio la conexion";

        if (kind == SFT_AUDIO) {
            STAT(stats.audio_bytes += h.length);
            audio_feed(s->data, h.length, h.width, h.height);   /* 48000 Hz, 2 canales */
            continue;
        }
        if (kind == SFT_VIDEO) { cur_w = h.width; cur_h = h.height; }
        if (kind == SFT_VIDEO)
            STAT(stats.video_bytes += h.length; stats.received++; stats.age_us_sum += h.age_us;
                 if (h.age_us > stats.age_us_max) stats.age_us_max = h.age_us);
        s->kind = kind == SFT_VIDEO ? ITEM_VIDEO : ITEM_STATUS;
        s->flags = h.flags;
        s->width = h.width;
        s->height = h.height;
        s->length = h.length;
        queue_write_end(&queue);
        *held = NULL;
    }
    return "Desconectado";
}

static bool run_thread(OSThread *t, OSThreadEntryPointFn fn, uint8_t *stack, OSThreadAttributes cpu)
{
    if (!OSCreateThread(t, fn, 0, NULL, stack + STACK_SIZE, STACK_SIZE, 15, cpu)) return false;
    OSResumeThread(t);
    return true;
}

static int stream_thread(int argc, void *argv)
{
    (void)argc; (void)argv;
    video_reset();
    audio_start();
    set_status("Conectando...");
    int fd = sft_connect(ip_text, SFT_PORT, 5000, &stop_flag, net_tune, &net_mode);
    if (fd < 0) {
        set_status("No se pudo conectar.\nRevisa la IP y que Connection este en Network.");
    } else {
        want_key = decoder_failed = false;
        queue_init(&queue);
        if (!run_thread(&decoder_thread, decoder_main, decoder_stack, OS_THREAD_ATTRIB_AFFINITY_CPU2)) {
            set_status("No se pudo crear el hilo de video");
        } else {
            set_status("Conectado. Abre un juego en la Switch.");
            slot_t *held = NULL;
            pad_reset();
            pad_start(fd);
            const char *why = receive_loop(fd, &held);
            pad_stop();
            if (!held) held = queue_write_begin(&queue);
            held->kind = ITEM_END;
            queue_write_end(&queue);
            OSJoinThread(&decoder_thread, NULL);
            video_hide();
            set_status(why);
        }
        sft_close(fd);
    }
    audio_stop();
    thread_done = true;
    return 0;
}

static volatile bool cleanup_done;

static int cleanup_main(int argc, void *argv)
{
    (void)argc; (void)argv;
    trace("video");
    video_shutdown();
    trace("memoria");
    for (int i = 0; i < QUEUE_SLOTS; i++) free(queue.slot[i].data);
    free(decoder_stack);
    free(thread_stack);
    cleanup_done = true;
    return 0;
}

static bool start_stream(void)
{
    snprintf(ip_text, sizeof(ip_text), "%d.%d.%d.%d", ip[0], ip[1], ip[2], ip[3]);
    stop_flag = thread_done = false;
    STAT(memset(&stats, 0, sizeof(stats)));
    ensure_audio();
    return run_thread(&thread, stream_thread, thread_stack, OS_THREAD_ATTRIB_AFFINITY_CPU0);
}

static void config_path(char *out, size_t n, const char *file)
{
    snprintf(out, n, "%s/wiiu/apps/frametap%s", WHBGetSdCardMountPath(), file);
}

static bool g_sd;

static void sd_log(const char *file, bool truncate, const char *fmt, ...)
{
    if (!g_sd) return;
    char path[256];
    config_path(path, sizeof(path), file);
    FILE *f = fopen(path, truncate ? "w" : "a");
    if (!f) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fclose(f);
}

static void log_header(const char *why, const uint8_t raw[SFT_HEADER_SIZE])
{
    static int count;
    if (count++ >= 30) return;                       /* sin llenar la SD */
    char hex[2 * SFT_HEADER_SIZE + 1];
    for (int i = 0; i < SFT_HEADER_SIZE; i++) snprintf(hex + 2 * i, 3, "%02x", raw[i]);
    sd_log("/error.txt", false, "%s %s t=%us %s\n", VERSION, why,
           (unsigned)(OSTicksToMilliseconds(OSGetTime()) / 1000), hex);
}

/* Registro de la salida: si la consola se cuelga al cerrar, la ultima linea dice donde. */
void trace(const char *what)
{
    static bool first = true;
    sd_log("/salida.txt", first, "%u %s\n", (unsigned)OSTicksToMilliseconds(OSGetTime()), what);
    first = false;
}

static void ensure_audio(void)
{
    if (audio_enabled() && !audio_available() && !audio_init_failed()) audio_init();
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

static void load_mode(void)
{
    char path[256];
    config_path(path, sizeof(path), "/red.txt");
    FILE *f = fopen(path, "r");
    if (!f) return;
    int m;
    if (fscanf(f, "%d", &m) == 1 && m >= 0 && m < NET_MODES) net_mode = m;
    fclose(f);
}

static void load_audio(void)
{
    char path[256];
    config_path(path, sizeof(path), "/audio.txt");
    FILE *f = fopen(path, "r");
    if (!f) return;
    int v;
    if (fscanf(f, "%d", &v) == 1) audio_set_enabled(v != 0);
    fclose(f);
}

static void save_audio(void)
{
    char path[256];
    config_path(path, sizeof(path), "/audio.txt");
    FILE *f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "%d\n", audio_enabled() ? 1 : 0);
    fclose(f);
}

static void load_pad(void)
{
    char path[256];
    config_path(path, sizeof(path), "/mando.txt");
    FILE *f = fopen(path, "r");
    if (!f) return;
    int v;
    if (fscanf(f, "%d", &v) == 1) pad_set_enabled(v != 0);
    fclose(f);
}

static void save_pad(void)
{
    char path[256];
    config_path(path, sizeof(path), "/mando.txt");
    FILE *f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "%d\n", pad_enabled() ? 1 : 0);
    fclose(f);
}

static void save_mode(void)
{
    char path[256];
    config_path(path, sizeof(path), "/red.txt");
    FILE *f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "%d\n", net_mode);
    fclose(f);
}

/* ---- medidor: una lectura por segundo, en pantalla y en la SD ---- */
static char meter_text[320];
static FILE *csv;
static OSTime meter_start, meter_last;
static uint32_t shown_count;

static void meter_begin(bool sd)
{
    meter_start = meter_last = OSGetTime();
    shown_count = 0;
    snprintf(meter_text, sizeof(meter_text), "Midiendo...");
    if (!sd) return;
    char path[256];
    config_path(path, sizeof(path), "/stats.csv");
    csv = fopen(path, "a");
    if (csv)
        fprintf(csv, "# " VERSION " red=%s\nsegundo,mbps_video,mbps_audio,recibidos,decodificados,mostrados,"
                     "decod_ms,decod_max_ms,espera_cola_pct,switch_ms,switch_max_ms,keyframes_pedidos,"
                     "rcvbuf,opciones_rechazadas,ancho,alto,opciones_rechazadas_nombres,audio_cola_ms,audio_vacios,audio_resync\n", net_mode_name(net_mode));
}

/* true cuando hay texto nuevo */
static bool meter_update(void)
{
    uint32_t us = since_us(meter_last);
    if (us < 1000000) return false;
    meter_last = OSGetTime();

    stats_t s;
    STAT(s = stats; memset(&stats, 0, sizeof(stats)));

    float secs = us / 1e6f;
    float video = s.video_bytes * 8 / 1e6f / secs, audio = s.audio_bytes * 8 / 1e6f / secs;
    float rx = s.received / secs, dec = s.decoded / secs, shown = shown_count / secs;
    float dec_ms = s.decoded ? s.decode_us_sum / 1000.0f / s.decoded : 0;
    float wait = 100.0f * s.queue_wait_us / us;
    float age = s.received ? s.age_us_sum / 1000.0f / s.received : 0;
    shown_count = 0;
    int aud_ms = audio_queued_ms();
    uint32_t aud_under = audio_take_underruns(), aud_resync = audio_take_resyncs();

    snprintf(meter_text, sizeof(meter_text),
             VERSION " %ux%u red %s %dK rech %s\n"
             "%.1f Mbps  fps %.0f/%.0f/%.0f  audio %s %d ms  mando %s\n"
             "decod %.1f ms (max %.1f)  cola %.0f%%",
             (unsigned)cur_w, (unsigned)cur_h, net_mode_name(net_mode), net_rcvbuf() / 1024,
             net_failed_names(), video,
             rx, dec, shown, !audio_enabled() ? "no" : audio_available() ? "si" : "no hay", aud_ms,
             !pad_enabled() ? "off" : !pad_accepts() ? "Switch no" : app_mode ? "app" : "SI", dec_ms, s.decode_us_max / 1000.0f, wait);
    if (csv) {
        int t = (int)(since_us(meter_start) / 1000000);
        fprintf(csv, "%d,%.2f,%.2f,%.1f,%.1f,%.1f,%.2f,%.2f,%.1f,%.1f,%.1f,%u,%d,%d,%u,%u,%s,%d,%u,%u\n", t, video, audio,
                rx, dec, shown, dec_ms, s.decode_us_max / 1000.0f, wait, age, s.age_us_max / 1000.0f,
                (unsigned)s.key_requests, net_rcvbuf(), net_failed_options(),
                (unsigned)cur_w, (unsigned)cur_h, net_failed_names(), aud_ms,
                (unsigned)aud_under, (unsigned)aud_resync);
        fflush(csv);
    }
    return true;
}

static void meter_end(void)
{
    if (csv) fclose(csv);
    csv = NULL;
}

static void paint_overlay(void) { Font_Draw(); }

static void paint_meter(void)
{
    Font_Clear();
    Font_SetSize(26);
    Font_SetColor(255, 255, 0, 255);
    Font_Print(40, 60, meter_text);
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
    Font_Print(80, 120, "Frame Tap U " VERSION);

    int n = 0;
    for (int i = 0; i < 4; i++)
        n += snprintf(line + n, sizeof(line) - n, (i == selected && !streaming) ? "[%d]%s" : " %d %s",
                      ip[i], i < 3 ? "." : "");
    Font_SetSize(80);
    Font_Print(80, 330, line);

    Font_SetSize(45);
    Font_Print(80, 480, streaming ? "B: desconectar   X: medidor   Y: audio"
        : "Cruceta izq/der: elegir   arriba/abajo: +1/-1\nL/R: -10/+10   A: conectar   HOME: salir");
    if (!streaming) {
        snprintf(line, sizeof(line), "Y: red %s     -: audio %s     +: mando %s", net_mode_name(net_mode),
                 audio_init_failed() ? "(no disponible)" : audio_enabled() ? "si" : "no",
                 pad_enabled() ? "si" : "no");
        Font_Print(80, 610, line);
    }
    Font_SetColor(120, 255, 120, 255);
    Font_Print(80, 760, status);
}

int main(void)
{
    WHBProcInit();
    WHBLogUdpInit();
    WHBGfxInit();
    OSInitMutex(&status_lock);
    OSInitMutex(&stats_lock);
    net_init();

    bool sd = WHBMountSdCard();
    g_sd = sd;
    if (sd) { load_ip(); load_mode(); load_audio(); load_pad(); }

    thread_stack = memalign(16, STACK_SIZE);
    decoder_stack = memalign(16, STACK_SIZE);
    bool buffers = true;
    for (int i = 0; i < QUEUE_SLOTS; i++) {
        queue.slot[i].data = memalign(0x400, SFT_MAX_VIDEO + 64);
        buffers = buffers && queue.slot[i].data;
    }
    bool ready = video_init() == 0 && thread_stack && decoder_stack && buffers;
    Font_Init();
    set_status(ready ? "Escribe la IP de tu Switch" : "Error al iniciar: memoria o video");

    uint32_t dim_was = 0, apd_was = 0;
    IMIsDimEnabled(&dim_was);
    IMIsAPDEnabled(&apd_was);

    int selected = 3;
    bool streaming = false, redraw = true;
    bool show_meter = true, meter_dirty = false, on_video = false;
    OSTime chord_start = 0;
    bool chord_done = false;
    uint32_t seen_version = 0;

    while (WHBProcIsRunning()) {
        VPADStatus pad;
        VPADReadError err;
        uint32_t down = 0;
        bool got_pad = false;
        if (VPADRead(VPAD_CHAN_0, &pad, 1, &err) == 1 && err == VPAD_READ_SUCCESS) { down = pad.trigger; got_pad = true; }

        if (streaming) {
            /* + y - a la vez, 1 s: cambia entre "mando" (los botones van a la Switch) y "app" */
            if (got_pad) {
                const uint32_t both = VPAD_BUTTON_PLUS | VPAD_BUTTON_MINUS;
                if ((pad.hold & both) == both) {
                    if (!chord_start) chord_start = OSGetTime();
                    else if (!chord_done && OSTicksToMilliseconds(OSGetTime() - chord_start) >= 1000) {
                        app_mode = !app_mode;
                        chord_done = true;
                        meter_dirty = true;
                    }
                } else chord_start = 0, chord_done = false;
                pad_update(&pad, pad_enabled() && pad_accepts() && !app_mode);
            }
            if (!(pad_enabled() && pad_accepts() && !app_mode)) {      /* si los botones van a la Switch, aqui no se usan */
                if (down & VPAD_BUTTON_B) stop_flag = true;
                if (down & VPAD_BUTTON_X) { show_meter = !show_meter; meter_dirty = true; }
                if (down & VPAD_BUTTON_Y) { audio_set_enabled(!audio_enabled()); ensure_audio(); if (sd) save_audio(); meter_dirty = true; }
            }
            if (thread_done) {
                OSJoinThread(&thread, NULL);
                streaming = false;
                app_mode = false;
                redraw = true;
                meter_end();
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
            if (down & VPAD_BUTTON_Y) {
                net_mode = (net_mode + 1) % NET_MODES;
                if (net_mode == NET_64K) net_mode = (net_mode + 1) % NET_MODES;   /* 64K: peor en las pruebas */
                redraw = true;
            }
            if (down & VPAD_BUTTON_MINUS) { audio_set_enabled(!audio_enabled()); if (sd) save_audio(); redraw = true; }
            if (down & VPAD_BUTTON_PLUS) { pad_set_enabled(!pad_enabled()); if (sd) save_pad(); redraw = true; }
            if (down & VPAD_BUTTON_A) {
                if (sd) { save_ip(); save_mode(); }
                streaming = start_stream();
                if (streaming) { IMDisableDim(); IMDisableAPD(); meter_begin(sd); }
                redraw = true;
            }
        }

        if (streaming && meter_update()) meter_dirty = true;

        if (streaming && video_has_picture()) {
            /* la capa de texto se comparte con el menu: repintarla al entrar */
            if (!on_video) meter_dirty = true;
            on_video = true;
            bool repaint = meter_dirty;
            if (repaint) { paint_meter(); meter_dirty = false; }
            if (video_draw(repaint, show_meter ? paint_overlay : NULL)) shown_count++;
            else OSSleepTicks(OSMillisecondsToTicks(2));
            redraw = true;      /* al perder la imagen, volver a pintar el texto */
        } else {
            on_video = false;
            if (redraw || status_version != seen_version) {
                seen_version = status_version;
                draw_menu(selected, streaming);
                redraw = false;
            }
            Font_Draw_TVDRC();
        }
    }

    trace("salir: bucle terminado");
    if (streaming) {
        stop_flag = true;
        OSJoinThread(&thread, NULL);
        trace("transmision detenida");
        meter_end();
    }
    if (dim_was) IMEnableDim();
    if (apd_was) IMEnableAPD();

    trace("texto");
    Font_Deinit();
    trace("audio");
    audio_shutdown();
    /* Tras HOME la GPU y el decodificador ya no son nuestros y cualquier llamada puede quedarse esperando.
       La limpieza va en un hilo aparte con limite de tiempo: si se cuelga, se sigue sin ella. */
    {
        static OSThread cleanup_thread;
        uint8_t *cstack = memalign(16, STACK_SIZE);
        cleanup_done = false;
        if (cstack && run_thread(&cleanup_thread, cleanup_main, cstack, OS_THREAD_ATTRIB_AFFINITY_CPU1)) {
            for (int ms = 0; !cleanup_done && ms < 2000; ms += 10) OSSleepTicks(OSMillisecondsToTicks(10));
            trace(cleanup_done ? "limpieza completa" : "limpieza colgada: se sigue sin ella");
        }
    }
    trace("graficos");
    WHBGfxShutdown();                                  /* el cierre normal de wut, en el hilo principal */
    trace("log udp");
    WHBLogUdpDeinit();
    trace("sd y proc (ultima linea)");
    if (sd) WHBUnmountSdCard();
    WHBProcShutdown();
    return 0;
}
