/* PC test: .namb + raw float32 mono 48 kHz in -> raw float32 out, using the embedded C kernel.
 * usage: pc_render model.namb in.f32 out.f32 [block] */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <time.h>
#include "nam_a2lite.h"

static uint32_t crc32(const uint8_t *p, size_t n)
{
    uint32_t c = 0xFFFFFFFFu;
    while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & -(c & 1)); }
    return ~c;
}

int main(int argc, char **argv)
{
    if (argc < 4) { fprintf(stderr, "usage: pc_render model.namb in.f32 out.f32 [block]\n"); return 1; }
    int block = argc > 4 ? atoi(argv[4]) : NAM_A2L_BLOCK;
    if (block < 1 || block > NAM_A2L_BLOCK) { fprintf(stderr, "block 1..%d\n", NAM_A2L_BLOCK); return 1; }

    FILE *fm = fopen(argv[1], "rb"); if (!fm) { perror("model"); return 1; }
    static uint8_t buf[128 + 4 * NAM_A2L_NWEIGHTS + 16];
    size_t sz = fread(buf, 1, sizeof buf, fm); fclose(fm);
    if (sz < 128 || memcmp(buf, "NAMB", 4)) { fprintf(stderr, "not a .namb\n"); return 1; }
    uint32_t nw, crc; memcpy(&nw, buf + 12, 4); memcpy(&crc, buf + 124, 4);
    if (sz != 128 + 4 * nw || crc32(buf + 128, 4 * nw) != crc) { fprintf(stderr, "size/CRC mismatch\n"); return 1; }
    fprintf(stderr, "model \"%s\", %u weights, CRC ok\n", (char *)buf + 32, nw);

    static nam_a2l_t m;
    int rc = nam_a2l_init(&m, (const float *)(buf + 128), (int)nw);
    if (rc) { fprintf(stderr, "init failed %d\n", rc); return 1; }

    FILE *fi = fopen(argv[2], "rb"), *fo = fopen(argv[3], "wb");
    float in[NAM_A2L_BLOCK], out[NAM_A2L_BLOCK];
    size_t n, total = 0;
    clock_t t0 = clock();
    while ((n = fread(in, 4, (size_t)block, fi)) > 0) {
        nam_a2l_process(&m, in, out, (int)n);
        fwrite(out, 4, n, fo); total += n;
    }
    double s = (double)(clock() - t0) / CLOCKS_PER_SEC;
    fclose(fi); fclose(fo);
    fprintf(stderr, "%zu samples in %.3f s (%.0fx realtime on this PC), sizeof(model state)=%zu bytes\n",
            total, s, total / 48000.0 / (s > 0 ? s : 1e-9), sizeof m);
    return 0;
}
