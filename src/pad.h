/* Controles del GamePad hacia la Switch (mensaje "SFTI"). Solo Wii U. SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdbool.h>
#include <vpad/input.h>

void pad_set_accepts(bool accepts);   /* solo true cuenta; aguanta 3 s sin nuevas cabeceras con el bit */
void pad_reset(void);                 /* al empezar una conexion */   /* la consola dice si acepta mando (flag 128 de sus cabeceras) */
bool pad_accepts(void);
void pad_set_enabled(bool on);        /* opcion del usuario, antes de conectar */
bool pad_enabled(void);
/* Estado del GamePad en cada vuelta del bucle principal. active = los botones van a la Switch. */
void pad_update(const VPADStatus *st, bool active);
bool pad_start(int fd);               /* arranca el hilo de envio para esta conexion */
void pad_stop(void);                  /* suelta el mando en la Switch y termina el hilo */
