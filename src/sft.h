/* Receptor del protocolo de red "SFTR" v2 de Switch Frame Tap.
 * Codigo propio, escrito a partir del formato en el cable. Portable (sockets BSD).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SFT_PORT         9950
#define SFT_HEADER_SIZE  32
#define SFT_MAX_VIDEO    (2u * 1024 * 1024)
#define SFT_MAX_AUDIO    65536u
#define SFT_MAX_STATUS   4096u

/* bits de 'flags' */
#define SFT_F_VIDEO  2
#define SFT_F_KEY    4
#define SFT_F_AUDIO  8
#define SFT_F_STATUS 16

typedef enum { SFT_BAD = -1, SFT_EMPTY, SFT_VIDEO, SFT_AUDIO, SFT_STATUS } sft_kind_t;

typedef struct {
    uint16_t flags;
    uint32_t width, height;   /* en audio: frecuencia y canales */
    uint32_t age_us;          /* video: antiguedad del cuadro en la Switch al enviarlo */
    uint32_t length;          /* bytes que siguen a la cabecera */
    uint32_t sequence;
} sft_header_t;

sft_kind_t sft_parse_header(const uint8_t raw[SFT_HEADER_SIZE], sft_header_t *out);

/* Ajusta el socket antes de conectar (opciones propias de cada plataforma). */
typedef void (*sft_tune_t)(int fd, void *ctx);

/* Todas las esperas revisan *stop cada ~100 ms. */
int  sft_connect(const char *ip, int port, int timeout_ms, const volatile bool *stop,
                 sft_tune_t tune, void *tune_ctx);  /* fd, o -1 */
/* 0 = leido entero; -1 = error, cierre o parada. idle_ok: esperar sin limite
 * al primer byte (la consola calla si no hay juego); despues, 5 s sin datos es error. */
int  sft_read(int fd, uint8_t *buf, size_t len, bool idle_ok, const volatile bool *stop);
int  sft_request_keyframe(int fd);
void sft_close(int fd);
