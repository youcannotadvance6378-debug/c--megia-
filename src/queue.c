/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "queue.h"

#ifdef __WIIU__
static void sem_start(q_sem_t *s, int n) { OSInitSemaphore(s, n); }
static void sem_take(q_sem_t *s) { OSWaitSemaphore(s); }
static void sem_give(q_sem_t *s) { OSSignalSemaphore(s); }
#else
#include <errno.h>
static void sem_start(q_sem_t *s, int n) { sem_init(s, 0, (unsigned)n); }
static void sem_take(q_sem_t *s) { while (sem_wait(s) != 0 && errno == EINTR) {} }
static void sem_give(q_sem_t *s) { sem_post(s); }
#endif

void queue_init(queue_t *q)
{
    q->head = q->tail = 0;
    sem_start(&q->free_slots, QUEUE_SLOTS);
    sem_start(&q->ready_slots, 0);
}

slot_t *queue_write_begin(queue_t *q) { sem_take(&q->free_slots); return &q->slot[q->head % QUEUE_SLOTS]; }
void queue_write_end(queue_t *q)      { q->head++; sem_give(&q->ready_slots); }
slot_t *queue_read_begin(queue_t *q)  { sem_take(&q->ready_slots); return &q->slot[q->tail % QUEUE_SLOTS]; }
void queue_read_end(queue_t *q)       { q->tail++; sem_give(&q->free_slots); }
