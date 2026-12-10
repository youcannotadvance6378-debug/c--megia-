/* Prueba en PC de src/sft.c contra tests/mock_switch.py */
#include <stdio.h>
#include <stdlib.h>
#include "../src/sft.h"

int main(int argc, char **argv)
{
    volatile bool stop = false;
    int fd = sft_connect("127.0.0.1", argc > 1 ? atoi(argv[1]) : SFT_PORT, 3000, &stop, NULL, NULL);
    if (fd < 0) { puts("connect failed"); return 1; }
    sft_request_keyframe(fd);
    static uint8_t buf[SFT_MAX_VIDEO];
    uint8_t raw[SFT_HEADER_SIZE];
    for (;;) {
        sft_header_t h;
        if (sft_read(fd, raw, sizeof raw, true, &stop)) { puts("end"); break; }
        sft_kind_t k = sft_parse_header(raw, &h);
        if (k == SFT_BAD) { puts("bad"); break; }
        if (k == SFT_EMPTY) { puts("empty"); continue; }
        if (sft_read(fd, buf, h.length, false, &stop)) { puts("truncated"); break; }
        uint32_t sum = 0;
        for (uint32_t i = 0; i < h.length; i++) sum += buf[i];
        printf("kind=%d flags=%u %ux%u len=%u seq=%u sum=%u age=%u in=%d\n", k, h.flags, h.width, h.height, h.length, h.sequence, sum, h.age_us, h.input);
    }
    sft_close(fd);
    return 0;
}
