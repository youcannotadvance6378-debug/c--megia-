/* La memoria extra (somemopt) y las opciones del socket siguen a Moonlight Wii U
 * (src/wiiu/net.c, GaryOderNichts, GPL-3.0) y moonlight-common-c (GPL-3.0).
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "net.h"

#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>

#include <coreinit/thread.h>
#include <nn/nets2/somemopt.h>
#include <whb/log.h>

#define NET_MEMORY_SIZE 0x300000   /* el maximo de somemopt */
#define NET_STACK_SIZE  (4 * 1024 * 1024)   /* como Moonlight */

static OSThread memory_thread;
static int memory_ready;
static volatile int rcvbuf_seen, failed;
static char failed_names[48] = "-";

/* somemopt no vuelve mientras la red usa la memoria: necesita su propio hilo */
static int memory_main(int argc, void *argv)
{
    (void)argc; (void)argv;
    void *mem = memalign(0x40, NET_MEMORY_SIZE);
    if (mem) {
        int rc = somemopt(SOMEMOPT_REQUEST_INIT, mem, NET_MEMORY_SIZE, SOMEMOPT_FLAGS_NONE);
        WHBLogPrintf("somemopt init: %d", rc);
    }
    return 0;
}

static void free_stack(OSThread *thread, void *stack) { (void)thread; free(stack); }

void net_init(void)
{
    uint8_t *stack = memalign(16, NET_STACK_SIZE);
    if (!stack) return;
    if (!OSCreateThread(&memory_thread, memory_main, 0, NULL,
                        stack + NET_STACK_SIZE, NET_STACK_SIZE, 0x10,
                        OS_THREAD_ATTRIB_AFFINITY_ANY | OS_THREAD_ATTRIB_DETACHED)) {
        free(stack);
        return;
    }
    OSSetThreadDeallocator(&memory_thread, free_stack);
    OSResumeThread(&memory_thread);
    somemopt(SOMEMOPT_REQUEST_WAIT_FOR_INIT, NULL, 0, SOMEMOPT_FLAGS_NONE);
    memory_ready = 1;
}

const char *net_mode_name(int mode)
{
    static const char *names[NET_MODES] = { "basica (como 0.1)", "mejorada 128K", "mejorada 512K", "mejorada 64K" };
    return (mode >= 0 && mode < NET_MODES) ? names[mode] : "?";
}

static void set_int(int fd, int option, int value, const char *name)
{
    if (setsockopt(fd, SOL_SOCKET, option, &value, sizeof(value)) == 0) return;
    size_t n = strlen(failed_names);
    if (failed == 0) n = 0;
    snprintf(failed_names + n, sizeof(failed_names) - n, "%s%s", n ? "+" : "", name);
    failed++;
}

void net_tune(int fd, void *ctx)
{
    int mode = *(const int *)ctx;
    failed = 0;
    strcpy(failed_names, "-");
    if (mode != NET_BASIC) {
        set_int(fd, SO_WINSCALE, 1, "WINSCALE");
        set_int(fd, SO_TCPSACK, 1, "SACK");
        if (memory_ready) set_int(fd, SO_RUSRBUF, 1, "RUSRBUF");
    }
    int kb = mode == NET_512K ? 512 : mode == NET_64K ? 64 : 128;
    set_int(fd, SO_RCVBUF, kb * 1024, "RCVBUF");

    int got = 0;
    socklen_t len = sizeof(got);
    rcvbuf_seen = getsockopt(fd, SOL_SOCKET, SO_RCVBUF, &got, &len) == 0 ? got : 0;
}

int net_rcvbuf(void) { return rcvbuf_seen; }
int net_failed_options(void) { return failed; }
const char *net_failed_names(void) { return failed_names; }
