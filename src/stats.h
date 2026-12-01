/* Contadores del medidor: los hilos suman; el principal los lee cada segundo.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdint.h>

typedef struct {
    uint32_t video_bytes, audio_bytes;
    uint32_t received, decoded;
    uint32_t decode_us_sum, decode_us_max;
    uint32_t queue_wait_us;        /* el receptor, parado porque la cola esta llena */
    uint32_t age_us_sum, age_us_max;   /* antiguedad en la Switch al enviar */
    uint32_t key_requests;
} stats_t;
