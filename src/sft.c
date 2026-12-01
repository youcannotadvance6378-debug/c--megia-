/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "sft.h"

#include <sys/types.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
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
    h->flags    = le16(raw + 6) & (uint16_t)~128;  /* 128: la consola acepta mando */
    h->width    = le32(raw + 8);
    h->height   = le32(raw + 12);
    h->age_us   = le32(raw + 16);
    h->length   = le32(raw + 20);
    h->sequence = le32(raw + 28);

    if (h->flags == 0 && h->length == 0) return SFT_EMPTY;
    if (h->flags & SFT_F_STATUS)
        return (h->length >= 8 && h->length <= SFT_MAX_STATUS) ? SFT_STATUS : SFT_BAD;
    if (h->flags & SFT_F_AUDIO)
        return (h->length > 0 && h->length <= SFT_MAX_AUDIO) ? SFT_AUDIO : SFT_BAD;
    if (!(h->flags & SFT_F_VIDEO)) return SFT_BAD;
    if (h->width < 64 || h->width > 1920 || h->height < 64 || h->height > 1088) return SFT_BAD;
    if ((h->width & 1) || (h->height & 1)) return SFT_BAD;
    if (h->length == 0 || h->length > SFT_MAX_VIDEO) return SFT_BAD;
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

int sft_request_keyframe(int fd)
{
    return send(fd, "SFTK", 4, 0) == 4 ? 0 : -1;
}

void sft_close(int fd) { if (fd >= 0) close(fd); }
