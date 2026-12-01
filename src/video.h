/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <stdint.h>

int  video_init(void);       /* hilo principal, despues de WHBGfxInit */
void video_shutdown(void);   /* con el hilo de red ya terminado */

/* hilo de red */
void video_reset(void);      /* conexion nueva: decodificador desde cero */
/* data necesita alineacion 0x400. 0 = bien; -1 = pedir keyframe; -2 = fatal */
int  video_decode(uint8_t *data, uint32_t len, bool keyframe, uint32_t w, uint32_t h);
void video_hide(void);       /* deja de mostrar el ultimo cuadro */

/* hilo principal: dibuja el cuadro nuevo, si lo hay */
bool video_has_picture(void);
/* force: redibuja el ultimo aunque no haya uno nuevo. overlay (o NULL) se
 * dibuja encima, en cada pantalla. Devuelve 1 = cuadro nuevo, 0 = nada nuevo. */
bool video_draw(bool force, void (*overlay)(void));
