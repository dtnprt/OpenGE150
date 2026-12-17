/* NAM A2-Lite inference in plain C - see nam_a2lite.h */
#include <string.h>
#include "nam_a2lite.h"

#ifndef NAM_HOT
#define NAM_HOT                     /* firmware: __attribute__((section(".ramfunc"))) */
#endif

static const int8_t kK[NAM_A2L_LAYERS] = {6,6,6,6,6,6,6, 6,6,6,6,6,6,6, 15,15, 6,6,6,6,6,6,6};
static const int16_t kD[NAM_A2L_LAYERS] = {1,3,7,17,41,101,239, 1,3,7,17,41,101,239, 1,13, 1,3,7,17,41,101,239};
#define LEAK 0.01f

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
        L->cols = (int16_t)(L->lookback + NAM_A2L_BLOCK);
        L->hist = mem + used * 3;
        used += L->cols;
        /* conv 3->3: read order out i, in j, tap k -> store [k*9 + j*3 + i] */
        for (int i = 0; i < 3; i++)
            for (int j = 0; j < 3; j++)
                for (int k = 0; k < K; k++)
                    L->conv_w[k * 9 + j * 3 + i] = *p++;
        for (int i = 0; i < 3; i++) L->conv_b[i] = *p++;
        for (int i = 0; i < 3; i++) L->mixin_w[i] = *p++;
        /* layer1x1: read order out c, in b -> store [b*3 + c] */
        for (int c = 0; c < 3; c++)
            for (int b = 0; b < 3; b++)
                L->l1x1_w[b * 3 + c] = *p++;
        for (int c = 0; c < 3; c++) L->l1x1_b[c] = *p++;
    }
    if (used > NAM_A2L_HIST_COLS) return -2;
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

/* write n frames (frame-major, 3 ch) into a ring of 'cols' columns at *wpos */
static inline void ring_write(float *hist, int cols, int16_t *wpos, const float *src, int n)
{
    int w = *wpos;
    int first = cols - w; if (first > n) first = n;
    memcpy(hist + w * 3, src, (size_t)first * 3 * sizeof(float));
    if (n > first) memcpy(hist, src + first * 3, (size_t)(n - first) * 3 * sizeof(float));
    w += n; if (w >= cols) w -= cols;
    *wpos = (int16_t)w;
}

/* start column of the block's frame 0, 'back' samples in the past */
static inline int ring_start(int wpos, int cols, int n, int back)
{
    int s = wpos - n - back;
    while (s < 0) s += cols;
    return s;
}

/* z[f] (+)= W(3x3) * hist[start+f], split at the ring wrap. seed: z = b + W*x */
#define GEMV3(DST_INIT)                                                        \
    for (int seg = 0; seg < 2; seg++) {                                        \
        int f0 = seg ? first : 0, f1 = seg ? n : first;                        \
        const float *src = hist + (size_t)(seg ? 0 : start) * 3;               \
        for (int f = f0; f < f1; f++, src += 3) {                              \
            float *zf = z + f * 3;                                             \
            float a0 = DST_INIT##0 + w0 * src[0];                              \
            float a1 = DST_INIT##1 + w1 * src[0];                              \
            float a2 = DST_INIT##2 + w2 * src[0];                              \
            a0 += w3 * src[1]; a1 += w4 * src[1]; a2 += w5 * src[1];           \
            a0 += w6 * src[2]; a1 += w7 * src[2]; a2 += w8 * src[2];           \
            zf[0] = a0; zf[1] = a1; zf[2] = a2;                                \
        }                                                                      \
    }

NAM_HOT static void layer_forward(nam_a2l_t *m, nam_a2l_layer_t *L, const float *cond, int n)
{
    float *hist = L->hist, *z = m->z;
    const int K = L->K, D = L->D, cols = L->cols;
    ring_write(hist, cols, &L->wpos, m->lin, n);

    for (int k = 0; k < K - 1; k++) {
        const float *wk = &L->conv_w[k * 9];
        const float w0 = wk[0], w1 = wk[1], w2 = wk[2], w3 = wk[3], w4 = wk[4];
        const float w5 = wk[5], w6 = wk[6], w7 = wk[7], w8 = wk[8];
        const int start = ring_start(L->wpos, cols, n, (K - 1 - k) * D);
        int first = cols - start; if (first > n) first = n;
        if (k == 0) {
            const float cb0 = L->conv_b[0], cb1 = L->conv_b[1], cb2 = L->conv_b[2];
            GEMV3(cb)
        } else {
#define zf_0 zf[0]
#define zf_1 zf[1]
#define zf_2 zf[2]
            GEMV3(zf_)
#undef zf_0
#undef zf_1
#undef zf_2
        }
    }

    /* last tap (offset 0) + mixin + LeakyReLU + head_sum + layer1x1 residual */
    const float *wk = &L->conv_w[(K - 1) * 9];
    const float c0 = wk[0], c1 = wk[1], c2 = wk[2], c3 = wk[3], c4 = wk[4];
    const float c5 = wk[5], c6 = wk[6], c7 = wk[7], c8 = wk[8];
    const float m0 = L->mixin_w[0], m1 = L->mixin_w[1], m2 = L->mixin_w[2];
    const float l00 = L->l1x1_w[0], l01 = L->l1x1_w[1], l02 = L->l1x1_w[2];
    const float l10 = L->l1x1_w[3], l11 = L->l1x1_w[4], l12 = L->l1x1_w[5];
    const float l20 = L->l1x1_w[6], l21 = L->l1x1_w[7], l22 = L->l1x1_w[8];
    const float lb0 = L->l1x1_b[0], lb1 = L->l1x1_b[1], lb2 = L->l1x1_b[2];
    const int start = ring_start(L->wpos, cols, n, 0);
    int first = cols - start; if (first > n) first = n;
    for (int seg = 0; seg < 2; seg++) {
        int f0 = seg ? first : 0, f1 = seg ? n : first;
        const float *src = hist + (size_t)(seg ? 0 : start) * 3;
        for (int f = f0; f < f1; f++, src += 3) {
            const float *zf = z + f * 3;
            float a0 = zf[0] + c0 * src[0];
            float a1 = zf[1] + c1 * src[0];
            float a2 = zf[2] + c2 * src[0];
            a0 += c3 * src[1]; a1 += c4 * src[1]; a2 += c5 * src[1];
            a0 += c6 * src[2]; a1 += c7 * src[2]; a2 += c8 * src[2];
            const float cf = cond[f];
            a0 += m0 * cf; a1 += m1 * cf; a2 += m2 * cf;
            a0 = (a0 >= 0.0f) ? a0 : a0 * LEAK;
            a1 = (a1 >= 0.0f) ? a1 : a1 * LEAK;
            a2 = (a2 >= 0.0f) ? a2 : a2 * LEAK;
            float *hs = m->hsum + f * 3;
            hs[0] += a0; hs[1] += a1; hs[2] += a2;
            float *li = m->lin + f * 3;
            li[0] += lb0 + l00 * a0 + l10 * a1 + l20 * a2;
            li[1] += lb1 + l01 * a0 + l11 * a1 + l21 * a2;
            li[2] += lb2 + l02 * a0 + l12 * a1 + l22 * a2;
        }
    }
}

NAM_HOT void nam_a2l_process(nam_a2l_t *m, const float *in, float *out, int n)
{
    const float r0 = m->rechannel_w[0], r1 = m->rechannel_w[1], r2 = m->rechannel_w[2];
    for (int f = 0; f < n; f++) {
        const float x = in[f];
        m->lin[f * 3 + 0] = r0 * x;
        m->lin[f * 3 + 1] = r1 * x;
        m->lin[f * 3 + 2] = r2 * x;
    }
    memset(m->hsum, 0, (size_t)n * 3 * sizeof(float));

    for (int li = 0; li < NAM_A2L_LAYERS; li++) layer_forward(m, &m->L[li], in, n);

    /* head: K=16, dilation 1, 3->1, bias, scale */
    const int hcols = NAM_A2L_HEAD_K - 1 + NAM_A2L_BLOCK;
    ring_write(m->head_hist, hcols, &m->head_wpos, m->hsum, n);
    for (int f = 0; f < n; f++) {
        float y = m->head_b;
        int col = m->head_wpos - n + f - (NAM_A2L_HEAD_K - 1);
        while (col < 0) col += hcols;
        for (int k = 0; k < NAM_A2L_HEAD_K; k++) {
            const float *src = &m->head_hist[col * 3];
            const float *wk = m->head_w[k];
            y += wk[0] * src[0];
            y += wk[1] * src[1];
            y += wk[2] * src[2];
            if (++col == hcols) col = 0;
        }
        out[f] = y * m->head_scale;
    }
}
