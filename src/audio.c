/* SPDX-License-Identifier: GPL-3.0-or-later */
#define SDL_MAIN_HANDLED
#include "audio.h"

#include <SDL2/SDL.h>

#define RATE        48000
#define BYTES_MS    (RATE / 1000 * 4)          /* s16 estereo: 4 bytes por muestra */
#define START_MS    100                        /* acumular esto antes de empezar a sonar */
#define MAX_MS      250                        /* si se acumula mas, se descarta un paquete (retraso) */

static SDL_AudioDeviceID dev;
static bool available, playing;
static volatile bool enabled = true;
static volatile uint32_t underruns, resyncs;

static bool init_failed;
bool audio_init_failed(void) { return init_failed; }

int audio_init(void)
{
    if (available) return 0;
    init_failed = true;
    SDL_SetMainReady();
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return -1;
    SDL_AudioSpec want, have;
    SDL_zero(want);
    want.freq = RATE;
    want.format = AUDIO_S16LSB;
    want.channels = 2;
    want.samples = 1024;
    dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);   /* sin cambios de formato */
    if (dev == 0) { SDL_QuitSubSystem(SDL_INIT_AUDIO); return -1; }
    available = true;
    init_failed = false;
    return 0;
}

void audio_shutdown(void)
{
    if (!available) return;
    available = false;
    SDL_CloseAudioDevice(dev);
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    dev = 0;
}

bool audio_available(void) { return available; }
void audio_set_enabled(bool on) { enabled = on; }
bool audio_enabled(void) { return enabled; }

void audio_start(void)
{
    if (!available) return;
    SDL_PauseAudioDevice(dev, 1);
    SDL_ClearQueuedAudio(dev);
    playing = false;
    underruns = resyncs = 0;
}

void audio_stop(void) { audio_start(); }

void audio_feed(const uint8_t *pcm, uint32_t length, uint32_t rate, uint32_t channels)
{
    if (!available || !enabled || rate != RATE || channels != 2 || length == 0) return;

    uint32_t queued = SDL_GetQueuedAudioSize(dev);
    if (playing && queued == 0) underruns++;   /* solo para el registro: no se pausa, el sonido sigue */
    if (queued > MAX_MS * BYTES_MS) {          /* demasiado atrasado: saltar este paquete (~21 ms), no todo */
        resyncs++;
        return;
    }
    if (SDL_QueueAudio(dev, pcm, length) != 0) return;
    if (!playing && queued + length >= START_MS * BYTES_MS) {
        SDL_PauseAudioDevice(dev, 0);
        playing = true;
    }
}

int audio_queued_ms(void)
{
    return available ? (int)(SDL_GetQueuedAudioSize(dev) / BYTES_MS) : 0;
}

uint32_t audio_take_underruns(void) { uint32_t v = underruns; underruns = 0; return v; }
uint32_t audio_take_resyncs(void)   { uint32_t v = resyncs;   resyncs = 0;   return v; }
