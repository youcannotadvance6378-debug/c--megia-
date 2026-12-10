/* Orden e integridad de la cola con dos hilos y ritmos distintos. */
#include <assert.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "../src/queue.h"

#define N 5000
static queue_t q;
static uint8_t bufs[QUEUE_SLOTS][4096];

static void *consumer(void *arg)
{
    (void)arg;
    for (uint32_t i = 0;; i++) {
        slot_t *s = queue_read_begin(&q);
        if (s->kind == 0) { assert(i == N); queue_read_end(&q); return NULL; }
        assert(s->width == i && s->length == 1 + i % 4096);
        for (uint32_t k = 0; k < s->length; k++) assert(s->data[k] == (uint8_t)i);
        if ((i / 500) % 2) usleep(30);          /* a ratos va mas lento */
        queue_read_end(&q);
    }
}

int main(void)
{
    for (int i = 0; i < QUEUE_SLOTS; i++) q.slot[i].data = bufs[i];
    queue_init(&q);
    pthread_t t;
    pthread_create(&t, NULL, consumer, NULL);
    for (uint32_t i = 0; i < N; i++) {
        slot_t *s = queue_write_begin(&q);
        s->kind = 1; s->width = i; s->length = 1 + i % 4096;
        memset(s->data, (uint8_t)i, s->length);
        queue_write_end(&q);
        if ((i / 700) % 2) usleep(20);
    }
    slot_t *s = queue_write_begin(&q);
    s->kind = 0;
    queue_write_end(&q);
    pthread_join(t, NULL);
    puts("OK: cola, 5000 paquetes en orden");
    return 0;
}
