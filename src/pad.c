/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "pad.h"

#include <malloc.h>
#include <string.h>

#include <coreinit/mutex.h>
#include <coreinit/thread.h>
#include <coreinit/time.h>

#include "sft.h"

#define PAD_STACK   (64 * 1024)
#define REPEAT_MS   100        /* la consola suelta todo tras 0,5 s sin mensajes */
#define DEADZONE    0.10f

/* bits de HidNpadButton */
enum { N_A = 0, N_B, N_X, N_Y, N_L3, N_R3, N_L, N_R, N_ZL, N_ZR, N_PLUS, N_MINUS,
       N_LEFT, N_UP, N_RIGHT, N_DOWN, N_HOME = 18 };

static OSMutex lock;
static bool lock_ready;
static OSThread thread;
static uint8_t *stack;
static volatile bool running, accepts;
static volatile uint32_t input_seen_ms;   /* ultima cabecera con el bit de mando */
#define ACCEPT_HOLD_MS 3000                /* no se pierde el mando por un paquete sin el bit */
static int pad_fd = -1;
static uint64_t cur_buttons;
static int cur_lx, cur_ly, cur_rx, cur_ry;
static bool cur_active;

static const struct { uint32_t vpad; int bit; } MAP[] = {
    { VPAD_BUTTON_A, N_A }, { VPAD_BUTTON_B, N_B }, { VPAD_BUTTON_X, N_X }, { VPAD_BUTTON_Y, N_Y },
    { VPAD_BUTTON_STICK_L, N_L3 }, { VPAD_BUTTON_STICK_R, N_R3 },
    { VPAD_BUTTON_L, N_L }, { VPAD_BUTTON_R, N_R }, { VPAD_BUTTON_ZL, N_ZL }, { VPAD_BUTTON_ZR, N_ZR },
    { VPAD_BUTTON_PLUS, N_PLUS }, { VPAD_BUTTON_MINUS, N_MINUS },
    { VPAD_BUTTON_LEFT, N_LEFT }, { VPAD_BUTTON_UP, N_UP }, { VPAD_BUTTON_RIGHT, N_RIGHT }, { VPAD_BUTTON_DOWN, N_DOWN },
    { VPAD_BUTTON_TV, N_HOME },       /* el boton TV hace de HOME de la Switch */
};

static int stick(float v)
{
    float a = v < 0 ? -v : v;
    if (a < DEADZONE) return 0;
    a = (a - DEADZONE) / (1.0f - DEADZONE);
    if (a > 1.0f) a = 1.0f;
    return (int)((v < 0 ? -a : a) * 32767.0f);
}

static volatile bool enabled = true;
void pad_set_enabled(bool on) { enabled = on; }
bool pad_enabled(void) { return enabled; }

static uint32_t now_ms(void) { return (uint32_t)OSTicksToMilliseconds(OSGetTime()); }

/* Solo "si" cuenta: un paquete sin el bit no quita el mando (antes hacia que la Switch lo conectara y desconectara sin parar). */
void pad_set_accepts(bool value)
{
    if (!value) return;
    input_seen_ms = now_ms();
    accepts = true;
}
void pad_reset(void) { accepts = false; }
bool pad_accepts(void) { return accepts && (uint32_t)(now_ms() - input_seen_ms) < ACCEPT_HOLD_MS; }

void pad_update(const VPADStatus *st, bool active)
{
    if (!lock_ready) { OSInitMutex(&lock); lock_ready = true; }
    uint64_t b = 0;
    uint32_t hold = st->hold;
    /* + y - juntos son el atajo de la app: no se mandan */
    if ((hold & (VPAD_BUTTON_PLUS | VPAD_BUTTON_MINUS)) == (VPAD_BUTTON_PLUS | VPAD_BUTTON_MINUS))
        hold &= ~(uint32_t)(VPAD_BUTTON_PLUS | VPAD_BUTTON_MINUS);
    for (unsigned i = 0; i < sizeof(MAP) / sizeof(MAP[0]); i++)
        if (hold & MAP[i].vpad) b |= 1ull << MAP[i].bit;
    OSLockMutex(&lock);
    cur_buttons = b;
    cur_lx = stick(st->leftStick.x);   cur_ly = stick(st->leftStick.y);
    cur_rx = stick(st->rightStick.x);  cur_ry = stick(st->rightStick.y);
    cur_active = active;
    OSUnlockMutex(&lock);
}

static int pad_main(int argc, void *argv)
{
    (void)argc; (void)argv;
    uint8_t msg[32], last[32];
    bool was_on = false;
    OSTime last_sent = 0;
    memset(last, 0, sizeof(last));
    while (running) {
        OSSleepTicks(OSMillisecondsToTicks(8));
        OSLockMutex(&lock);
        bool on = cur_active && pad_accepts();
        sft_make_pad(msg, on, on ? cur_buttons : 0, cur_lx, cur_ly, cur_rx, cur_ry);
        OSUnlockMutex(&lock);
        if (!on) {
            if (was_on) { sft_make_pad(msg, false, 0, 0, 0, 0, 0); sft_send(pad_fd, msg, 32); was_on = false; }
            continue;
        }
        bool same = memcmp(msg, last, 32) == 0;
        if (same && OSTicksToMilliseconds(OSGetTime() - last_sent) < REPEAT_MS) continue;
        int r = sft_send(pad_fd, msg, 32);
        if (r == 0) { memcpy(last, msg, 32); last_sent = OSGetTime(); was_on = true; }
        else if (r < 0) break;
    }
    if (was_on) { sft_make_pad(msg, false, 0, 0, 0, 0, 0); sft_send(pad_fd, msg, 32); }
    return 0;
}

bool pad_start(int fd)
{
    if (!lock_ready) { OSInitMutex(&lock); lock_ready = true; }
    if (!stack) stack = memalign(16, PAD_STACK);
    if (!stack) return false;
    pad_fd = fd;
    running = true;
    if (!OSCreateThread(&thread, pad_main, 0, NULL, stack + PAD_STACK, PAD_STACK, 15, OS_THREAD_ATTRIB_AFFINITY_ANY)) {
        running = false;
        return false;
    }
    OSResumeThread(&thread);
    return true;
}

void pad_stop(void)
{
    if (!running) return;
    running = false;
    OSJoinThread(&thread, NULL);
    pad_fd = -1;
}
