/* Block FIR for cabinet IRs (time domain, exact). History is a mirrored ring so every
 * output tile reads one contiguous run. Tiled: TILE outputs stay in registers while
 * the IR taps stream once per tile (1 coefficient load + 1 sample load per FMA). */
#include <string.h>
#include "fir.h"

#ifndef FIR_HOT
#define FIR_HOT __attribute__((section(".ramfunc")))
#endif
#define TILE 8

void fir_init(fir_t *f) { memset(f, 0, sizeof *f); }

void fir_set_ir(fir_t *f, const float *h, int len)
{
    if (len > FIR_MAX_TAPS) len = FIR_MAX_TAPS;
    if (len < 1) len = 1;
    /* store reversed so the inner loop walks history and coefficients in the same direction */
    for (int i = 0; i < len; i++) f->h_rev[i] = h[len - 1 - i];
    f->len = len;
}

FIR_HOT void fir_process(fir_t *f, const float *in, float *out, int n)
{
    /* history layout: [ ring of FIR_RING samples ][ mirror of the first FIR_BLOCK ] */
    int w = f->wpos;
    for (int i = 0; i < n; i++) {
        f->hist[w] = in[i];
        if (w < FIR_BLOCK) f->hist[FIR_RING + w] = in[i];
        if (++w == FIR_RING) w = 0;
    }
    f->wpos = w;
    const int len = f->len;
    int start = w - n - (len - 1);
    while (start < 0) start += FIR_RING;
    /* contiguous run needed: n + len - 1 samples from start; guaranteed by the mirror only up
     * to FIR_BLOCK past the end, so split taps at the wrap point */
    for (int t0 = 0; t0 < n; t0 += TILE) {
        float acc[TILE];
        for (int t = 0; t < TILE; t++) acc[t] = 0.0f;
        int s = start + t0;
        if (s >= FIR_RING) s -= FIR_RING;
        const float *h = f->h_rev;
        int k = 0;
        while (k < len) {
            int run = FIR_RING - s;                 /* taps until the ring wraps (mirror covers TILE) */
            if (run > len - k) run = len - k;
            const float *x = f->hist + s;
            const float *hc = h + k;
            int j = 0;
            /* 8 taps x 8 outputs per step: 15 samples + 8 accumulators in registers */
            for (; j + 8 <= run; j += 8) {
                float xv[15];
#pragma GCC unroll 15
                for (int q = 0; q < 15; q++) xv[q] = x[j + q];
#pragma GCC unroll 8
                for (int jj = 0; jj < 8; jj++) {
                    const float c = hc[j + jj];
#pragma GCC unroll 8
                    for (int t = 0; t < TILE; t++) acc[t] += c * xv[jj + t];
                }
            }
            for (; j < run; j++) {
                const float c = hc[j];
#pragma GCC unroll 8
                for (int t = 0; t < TILE; t++) acc[t] += c * x[j + t];
            }
            k += run; s += run; if (s >= FIR_RING) s -= FIR_RING;
        }
        for (int t = 0; t < TILE; t++) out[t0 + t] = acc[t];
    }
}
