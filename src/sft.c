/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sft.h"

#include <sys/types.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <stdatomic.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

/* El protocolo es little-endian y la Wii U es big-endian: leer byte a byte. */
static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t le32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

sft_kind_t sft_parse_header(const uint8_t raw[SFT_HEADER_SIZE], sft_header_t *h)
{
    if (memcmp(raw, "SFTR", 4) != 0 || le16(raw + 4) != 2) return SFT_BAD;
    uint16_t raw_flags = le16(raw + 6);
    h->input    = (raw_flags & SFT_F_INPUT) != 0;
    h->flags    = raw_flags & (uint16_t)~SFT_F_INPUT;
    h->width    = le32(raw + 8);
    h->height   = le32(raw + 12);
    h->age_us   = le32(raw + 16);
    h->length   = le32(raw + 20);
    h->sequence = le32(raw + 28);

    if (h->length > SFT_MAX_SKIP) return SFT_BAD;
    if (h->flags == 0 && h->length == 0) return SFT_EMPTY;
    if (h->flags & SFT_F_STATUS)
        return (h->length >= 8 && h->length <= SFT_MAX_STATUS) ? SFT_STATUS : SFT_SKIP;
    if (h->flags & SFT_F_AUDIO)
        return (h->length > 0 && h->length <= SFT_MAX_AUDIO) ? SFT_AUDIO : SFT_SKIP;
    if (!(h->flags & SFT_F_VIDEO)) return SFT_SKIP;
    if (h->width < 64 || h->width > 1920 || h->height < 64 || h->height > 1088) return SFT_SKIP;
    if ((h->width & 1) || (h->height & 1)) return SFT_SKIP;
    if (h->length == 0 || h->length > SFT_MAX_VIDEO) return SFT_SKIP;
    return SFT_VIDEO;
}

/* 1 = listo, 0 = aun no (100 ms), -1 = error */
static int wait_fd(int fd, bool for_write)
{
    fd_set set;
    FD_ZERO(&set);
    FD_SET(fd, &set);
    struct timeval tv = { 0, 100000 };
    int r = select(fd + 1, for_write ? NULL : &set, for_write ? &set : NULL, NULL, &tv);
    if (r < 0) return errno == EINTR ? 0 : -1;
    return r > 0 ? 1 : 0;
}

int sft_connect(const char *ip, int port, int timeout_ms, const volatile bool *stop,
                sft_tune_t tune, void *tune_ctx)
{
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, ip, &addr.sin_addr) != 1) return -1;

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    if (tune) tune(fd, tune_ctx);

    int fl = fcntl(fd, F_GETFL, 0);
    if (fl < 0 || fcntl(fd, F_SETFL, fl | O_NONBLOCK) < 0) goto fail;

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        if (errno != EINPROGRESS) goto fail;
        int ready = 0;
        for (int t = 0; t < timeout_ms && !ready; t += 100) {
            if (*stop) goto fail;
            ready = wait_fd(fd, true);
            if (ready < 0) goto fail;
        }
        int err = 0;
        socklen_t n = sizeof(err);
        if (!ready || getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &n) != 0 || err != 0) goto fail;
    }
    return fd;
fail:
    close(fd);
    return -1;
}

int sft_read(int fd, uint8_t *buf, size_t len, bool idle_ok, const volatile bool *stop)
{
    size_t done = 0;
    int quiet_ms = 0;
    while (done < len) {
        if (*stop) return -1;
        int w = wait_fd(fd, false);
        if (w < 0) return -1;
        if (w == 0) {
            if (!(idle_ok && done == 0) && (quiet_ms += 100) >= 5000) return -1;
            continue;
        }
        ssize_t n = recv(fd, buf + done, len - done, 0);
        if (n > 0) { done += (size_t)n; quiet_ms = 0; }
        else if (n == 0) return -1;
        else if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) return -1;
    }
    return 0;
}

int sft_resync(int fd, uint8_t raw[SFT_HEADER_SIZE], const volatile bool *stop)
{
    for (size_t scanned = 0; scanned < (4u << 20); ) {
        for (size_t k = 1; k + 6 <= SFT_HEADER_SIZE; k++) {
            if (memcmp(raw + k, "SFTR", 4) == 0 && raw[k + 4] == 2 && raw[k + 5] == 0) {
                memmove(raw, raw + k, SFT_HEADER_SIZE - k);
                return sft_read(fd, raw + SFT_HEADER_SIZE - k, k, false, stop);
            }
        }
        memmove(raw, raw + SFT_HEADER_SIZE - 5, 5);     /* la marca puede quedar partida entre dos lecturas */
        if (sft_read(fd, raw + 5, SFT_HEADER_SIZE - 5, false, stop)) return -1;
        scanned += SFT_HEADER_SIZE - 5;
    }
    return -1;
}

static atomic_flag send_lock = ATOMIC_FLAG_INIT;

int sft_send(int fd, const void *buf, size_t len)
{
    while (atomic_flag_test_and_set(&send_lock)) { }
    const uint8_t *p = buf;
    size_t done = 0;
    int result = 0;
    for (int tries = 0; done < len; ) {
        ssize_t n = send(fd, p + done, len - done, 0);
        if (n > 0) { done += (size_t)n; continue; }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
            if (done == 0) { result = 1; break; }       /* nada enviado: se puede descartar */
            if (++tries > 50) { result = -1; break; }   /* mitad de un mensaje: hay que terminarlo */
            wait_fd(fd, true);
            continue;
        }
        result = -1;
        break;
    }
    atomic_flag_clear(&send_lock);
    return result;
}

int sft_request_keyframe(int fd)
{
    return sft_send(fd, "SFTK", 4) < 0 ? -1 : 0;   /* socket lleno (1): se pierde esta peticion, se repite luego */
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}

static int32_t clamp_stick(int v) { return v < -32767 ? -32767 : v > 32767 ? 32767 : v; }

void sft_make_pad(uint8_t out[32], bool on, uint64_t buttons, int lx, int ly, int rx, int ry)
{
    out[0] = 'S'; out[1] = 'F'; out[2] = 'T'; out[3] = 'I';
    put32(out + 4, on ? 1u : 0u);
    put32(out + 8, (uint32_t)buttons);
    put32(out + 12, (uint32_t)(buttons >> 32));
    put32(out + 16, (uint32_t)clamp_stick(lx));
    put32(out + 20, (uint32_t)clamp_stick(ly));
    put32(out + 24, (uint32_t)clamp_stick(rx));
    put32(out + 28, (uint32_t)clamp_stick(ry));
}

void sft_close(int fd) { if (fd >= 0) close(fd); }
