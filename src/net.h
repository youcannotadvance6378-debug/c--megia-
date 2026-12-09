/* Opciones de red de la Wii U. SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

enum { NET_BASIC, NET_128K, NET_512K, NET_64K, NET_MODES };

void net_init(void);                 /* una vez, al arrancar */
const char *net_mode_name(int mode);
void net_tune(int fd, void *mode);   /* sft_tune_t; mode apunta a un int */
int  net_rcvbuf(void);               /* lo que informo el sistema (bytes, 0 = no se sabe) */
int  net_failed_options(void);       /* cuantas opciones rechazo */
const char *net_failed_names(void);  /* cuales (ej. "WINSCALE+SACK"), "-" si ninguna */
