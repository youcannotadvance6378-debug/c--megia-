/* Cola corta entre el hilo que recibe y el que decodifica (un productor y un
 * consumidor). No descarta: los cuadros P dependen de los anteriores. Si se
 * llena, el receptor espera y la Switch nota que el enlace va lleno.
 * SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once
#include <stdint.h>

#ifdef __WIIU__
#include <coreinit/semaphore.h>
typedef OSSemaphore q_sem_t;
#else
#include <semaphore.h>
typedef sem_t q_sem_t;
#endif

/* uno decodificandose, uno esperando y uno llegando */
#define QUEUE_SLOTS 3

typedef struct {
    int kind;              /* lo define quien usa la cola */
    uint16_t flags;
    uint32_t width, height, length;
    uint8_t *data;         /* lo reserva quien usa la cola */
} slot_t;

typedef struct {
    slot_t slot[QUEUE_SLOTS];
    q_sem_t free_slots, ready_slots;
    unsigned head, tail;   /* head: solo productor; tail: solo consumidor */
} queue_t;

void    queue_init(queue_t *q);       /* conserva los punteros data */
slot_t *queue_write_begin(queue_t *q);  /* espera un hueco */
void    queue_write_end(queue_t *q);
slot_t *queue_read_begin(queue_t *q);   /* espera un paquete */
void    queue_read_end(queue_t *q);
