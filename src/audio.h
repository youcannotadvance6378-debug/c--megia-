/* Audio de la Switch: PCM s16 estereo a 48 kHz sin comprimir, reproducido con SDL2
 * (como hace Moonlight Wii U). SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>

int  audio_init(void);                 /* una vez, al arrancar; 0 = bien. Sin audio la app sigue sola */
void audio_shutdown(void);
bool audio_available(void);
bool audio_init_failed(void);         /* se intento y no funciono */
void audio_set_enabled(bool on);
bool audio_enabled(void);
void audio_start(void);                /* al empezar una conexion */
void audio_stop(void);                 /* al terminarla */
/* un paquete de audio de la Switch; ignora lo que no sea 48 kHz estereo */
void audio_feed(const uint8_t *pcm, uint32_t length, uint32_t rate, uint32_t channels);

int      audio_queued_ms(void);        /* lo que espera para sonar */
uint32_t audio_take_underruns(void);   /* veces que se quedo sin datos desde la ultima llamada */
uint32_t audio_take_resyncs(void);     /* veces que se descarto lo acumulado por exceso */
