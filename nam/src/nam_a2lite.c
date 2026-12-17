/* NAM A2-Lite inference, optimized for Cortex-M7 (same API as nam_a2lite.c).
 *
 * Optimizations vs. the straight port:
 *  - mirrored ring buffers: every tap reads one contiguous run of frames, no wrap split
 *  - frame tiling: TILE frames keep their 3 accumulators in FP registers across all K taps,
 *    the conv output z never touches memory; weights are loaded once per tap per tile
 *  - last tap fused with mixin / LeakyReLU / head_sum / layer1x1 in registers
 *  - LeakyReLU as max(a, 0.01*a) -> vmul + vmaxnm, branch free
 *  - head convolution tiled the same way (weights per tap in registers)
 * Math is the same as NeuralAmpModelerCore's A2 fast path; summation order per output is identical,
 * so with -ffp-contract=off results are bit-exact, with FMA contraction the error is ~1e-7.
 */
#include <string.h>
#include "nam_a2lite.h"

#ifndef NAM_HOT
#define NAM_HOT
#endif
#ifndef NAM_TILE
#define NAM_TILE 4
#endif
#if (NAM_A2L_BLOCK % NAM_TILE) != 0
#error "NAM_A2L_BLOCK must be a multiple of NAM_TILE"
#endif
#define HEAD_TILE 8
#ifndef NAM_FOLD_BIAS
#define NAM_FOLD_BIAS 0
#endif

static const int8_t kK[NAM_A2L_LAYERS] = {6,6,6,6,6,6,6, 6,6,6,6,6,6,6, 15,15, 6,6,6,6,6,6,6};
static const int16_t kD[NAM_A2L_LAYERS] = {1,3,7,17,41,101,239, 1,3,7,17,41,101,239, 1,13, 1,3,7,17,41,101,239};
#define LEAK 0.01f

static inline float leaky(float a) { return __builtin_fmaxf(a, a * LEAK); }

int nam_a2l_receptive_field(void)
{
    int rf = 1;
    for (int i = 0; i < NAM_A2L_LAYERS; i++) rf += (kK[i] - 1) * kD[i];
    return rf + NAM_A2L_HEAD_K - 1;
}

int nam_a2l_init(nam_a2l_t *m, const float *w, int n)
{
    if (n != NAM_A2L_NWEIGHTS) return -1;
    const float *p = w;
    for (int c = 0; c < 3; c++) m->rechannel_w[c] = *p++;
    float *mem = m->hist_mem;
    int used = 0;
    for (int li = 0; li < NAM_A2L_LAYERS; li++) {
        nam_a2l_layer_t *L = &m->L[li];
        const int K = kK[li];
        L->K = (int16_t)K; L->D = kD[li];
        L->lookback = (int16_t)((K - 1) * kD[li]);
        L->cols = (int16_t)(L->lookback + NAM_A2L_BLOCK);    /* logical ring size */
        L->hist = mem + used * 3;
        used += L->cols + NAM_A2L_BLOCK;                     /* + mirror of the first BLOCK columns */
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++)
                for (int k = 0; k < K; k++)
                    L->conv_w[k * 9 + j * 3 + i] = *p++;
        for (int i = 0; i < 3; i++) L->conv_b[i] = *p++;
        for (int i = 0; i < 3; i++) L->mixin_w[i] = *p++;
        for (int c = 0; c < 3; c++)
            for (int b = 0; b < 3; b++)
                L->l1x1_w[b * 3 + c] = *p++;
        for (int c = 0; c < 3; c++) L->l1x1_b[c] = *p++;
    }
    if (used > NAM_A2L_HIST_COLS) return -2;
#if NAM_FOLD_BIAS
    /* The residual stream gets +l1x1_b after every layer. That constant reaches every later
     * layer's conv: conv(x + B) = conv(x) + (sum_k W_k) B. Fold it into conv_b and drop the add.
     * Only the start-up transient (one receptive field) differs; afterwards the output equals
     * the reference up to rounding. */
    {
        float B[3] = {0, 0, 0};
        for (int li = 0; li < NAM_A2L_LAYERS; li++) {
            nam_a2l_layer_t *L = &m->L[li];
            for (int i = 0; i < 3; i++) {
                float acc = 0;
                for (int k = 0; k < L->K; k++)
                    for (int j = 0; j < 3; j++) acc += L->conv_w[k * 9 + j * 3 + i] * B[j];
                L->conv_b[i] += acc;
            }
            for (int c = 0; c < 3; c++) { B[c] += L->l1x1_b[c]; L->l1x1_b[c] = 0.0f; }
        }
    }
#endif
    for (int j = 0; j < 3; j++)
        for (int k = 0; k < NAM_A2L_HEAD_K; k++)
            m->head_w[k][j] = *p++;
    m->head_b = *p++;
    m->head_scale = *p++;
    if (p - w != n) return -3;
    nam_a2l_reset(m);
    return 0;
}

void nam_a2l_reset(nam_a2l_t *m)
{
    memset(m->hist_mem, 0, sizeof m->hist_mem);
    memset(m->head_hist, 0, sizeof m->head_hist);
    for (int li = 0; li < NAM_A2L_LAYERS; li++) m->L[li].wpos = 0;
    m->head_wpos = 0;
}

/* Write n frames at *wpos into a ring of 'cols' logical columns that has a mirror of
 * columns [0, BLOCK) at [cols, cols+BLOCK). After this, any run of <= BLOCK frames
 * starting at a column in [0, cols) can be read contiguously. */
static inline void ring_write_mirror(float *hist, int cols, int16_t *wpos, const float *src, int n)
{
    int w = *wpos;
    int first = cols - w; if (first > n) first = n;
    memcpy(hist + w * 3, src, (size_t)first * 3 * sizeof(float));
    if (w < NAM_A2L_BLOCK) {                                   /* mirror part of segment 1 */
        int mlen = NAM_A2L_BLOCK - w; if (mlen > first) mlen = first;
        memcpy(hist + (cols + w) * 3, src, (size_t)mlen * 3 * sizeof(float));
    }
    if (n > first) {                                           /* wrapped segment starts at 0 */
        int rem = n - first;
        memcpy(hist, src + first * 3, (size_t)rem * 3 * sizeof(float));
        int mlen = rem < NAM_A2L_BLOCK ? rem : NAM_A2L_BLOCK;
        memcpy(hist + cols * 3, src + first * 3, (size_t)mlen * 3 * sizeof(float));
    }
    w += n; if (w >= cols) w -= cols;
    *wpos = (int16_t)w;
}

static inline int ring_start(int wpos, int cols, int n, int back)
{
    int s = wpos - n - back;
    while (s < 0) s += cols;
    return s;
}

/* One layer, kernel size known at compile time (inlined for K=6 and K=15). */
static inline __attribute__((always_inline))
void layer_k(nam_a2l_t *m, nam_a2l_layer_t *L, const float *cond, int n, const int K)
{
    float *hist = L->hist;
    const int D = L->D, cols = L->cols;
    ring_write_mirror(hist, cols, &L->wpos, m->lin, n);

    const float *src[15];
    for (int k = 0; k < K; k++)
        src[k] = hist + ring_start(L->wpos, cols, n, (K - 1 - k) * D) * 3;

    const float *cw = L->conv_w;
    const float cb0 = L->conv_b[0], cb1 = L->conv_b[1], cb2 = L->conv_b[2];

    for (int t0 = 0; t0 < n; t0 += NAM_TILE) {
        float z0[NAM_TILE], z1[NAM_TILE], z2[NAM_TILE];
#pragma GCC unroll 16
        for (int t = 0; t < NAM_TILE; t++) { z0[t] = cb0; z1[t] = cb1; z2[t] = cb2; }

#pragma GCC unroll 15
        for (int k = 0; k < K; k++) {
            const float *wk = cw + k * 9;
            const float w0 = wk[0], w1 = wk[1], w2 = wk[2], w3 = wk[3], w4 = wk[4];
            const float w5 = wk[5], w6 = wk[6], w7 = wk[7], w8 = wk[8];
            const float *s = src[k] + t0 * 3;
#pragma GCC unroll 16
            for (int t = 0; t < NAM_TILE; t++) {
                const float s0 = s[t * 3 + 0], s1 = s[t * 3 + 1], s2 = s[t * 3 + 2];
                z0[t] += w0 * s0; z1[t] += w1 * s0; z2[t] += w2 * s0;
                z0[t] += w3 * s1; z1[t] += w4 * s1; z2[t] += w5 * s1;
                z0[t] += w6 * s2; z1[t] += w7 * s2; z2[t] += w8 * s2;
            }
        }

        const float m0 = L->mixin_w[0], m1 = L->mixin_w[1], m2 = L->mixin_w[2];
        const float *lw = L->l1x1_w, *lb = L->l1x1_b;
        float *hs = m->hsum + t0 * 3, *li = m->lin + t0 * 3;
        const float *cf = cond + t0;
#pragma GCC unroll 16
        for (int t = 0; t < NAM_TILE; t++) {
            const float c = cf[t];
            const float a0 = leaky(z0[t] + m0 * c);
            const float a1 = leaky(z1[t] + m1 * c);
            const float a2 = leaky(z2[t] + m2 * c);
            hs[t * 3 + 0] += a0; hs[t * 3 + 1] += a1; hs[t * 3 + 2] += a2;
#if NAM_FOLD_BIAS
            (void)lb;
            li[t * 3 + 0] += lw[0] * a0 + lw[3] * a1 + lw[6] * a2;
            li[t * 3 + 1] += lw[1] * a0 + lw[4] * a1 + lw[7] * a2;
            li[t * 3 + 2] += lw[2] * a0 + lw[5] * a1 + lw[8] * a2;
#else
            li[t * 3 + 0] += lb[0] + lw[0] * a0 + lw[3] * a1 + lw[6] * a2;
            li[t * 3 + 1] += lb[1] + lw[1] * a0 + lw[4] * a1 + lw[7] * a2;
            li[t * 3 + 2] += lb[2] + lw[2] * a0 + lw[5] * a1 + lw[8] * a2;
#endif
        }
    }
}

NAM_HOT static void layer6(nam_a2l_t *m, nam_a2l_layer_t *L, const float *cond, int n)  { layer_k(m, L, cond, n, 6); }
NAM_HOT static void layer15(nam_a2l_t *m, nam_a2l_layer_t *L, const float *cond, int n) { layer_k(m, L, cond, n, 15); }

NAM_HOT void nam_a2l_process(nam_a2l_t *m, const float *in, float *out, int n)
{
    /* n must be a multiple of NAM_TILE and <= NAM_A2L_BLOCK (firmware uses full blocks) */
    const float r0 = m->rechannel_w[0], r1 = m->rechannel_w[1], r2 = m->rechannel_w[2];
    for (int f = 0; f < n; f++) {
        const float x = in[f];
        m->lin[f * 3 + 0] = r0 * x;
        m->lin[f * 3 + 1] = r1 * x;
        m->lin[f * 3 + 2] = r2 * x;
        m->hsum[f * 3 + 0] = 0.0f; m->hsum[f * 3 + 1] = 0.0f; m->hsum[f * 3 + 2] = 0.0f;
    }

    for (int li = 0; li < NAM_A2L_LAYERS; li++) {
        nam_a2l_layer_t *L = &m->L[li];
        if (L->K == 6) layer6(m, L, in, n); else layer15(m, L, in, n);
    }

    /* head: K=16, dilation 1, 3 -> 1, tiled */
    const int hcols = NAM_A2L_HEAD_K - 1 + NAM_A2L_BLOCK;
    ring_write_mirror(m->head_hist, hcols, &m->head_wpos, m->hsum, n);
    const int hstart = ring_start(m->head_wpos, hcols, n, NAM_A2L_HEAD_K - 1);
    for (int t0 = 0; t0 < n; t0 += HEAD_TILE) {
        float y[HEAD_TILE];
#pragma GCC unroll 16
        for (int t = 0; t < HEAD_TILE; t++) y[t] = m->head_b;
        for (int k = 0; k < NAM_A2L_HEAD_K; k++) {
            int col = hstart + k; if (col >= hcols) col -= hcols;   /* start of run; mirror covers the rest */
            const float *s = m->head_hist + (col + t0) * 3;
            const float w0 = m->head_w[k][0], w1 = m->head_w[k][1], w2 = m->head_w[k][2];
#pragma GCC unroll 16
            for (int t = 0; t < HEAD_TILE; t++) {
                y[t] += w0 * s[t * 3 + 0];
                y[t] += w1 * s[t * 3 + 1];
                y[t] += w2 * s[t * 3 + 2];
            }
        }
#pragma GCC unroll 16
        for (int t = 0; t < HEAD_TILE; t++) out[t0 + t] = y[t] * m->head_scale;
    }
}
