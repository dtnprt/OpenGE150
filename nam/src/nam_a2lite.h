/* NAM A2-Lite inference in plain C (no malloc, no libc beyond memset/memcpy)
 *
 * Port of NeuralAmpModelerCore's A2 fast path (NAM/standard/a2/model.cpp, MIT,
 * (c) Steven Atkinson / TONE3000) for Cortex-M7. Same math, same summation order.
 *
 * Architecture (fixed for every A2 model, Lite = 3 channels):
 *   rechannel 1->3, 23 x [dilated conv 3->3 (K=6 or 15) + input mixin + LeakyReLU(0.01)
 *   -> head_sum += a ; residual += layer1x1(a)], head conv 3->1 (K=16), * head_scale
 *   1871 weights, 48 kHz.
 */
#pragma once
#include <stdint.h>

#ifndef NAM_A2L_BLOCK
#define NAM_A2L_BLOCK 32            /* max frames per nam_a2l_process() call */
#endif

#define NAM_A2L_C        3
#define NAM_A2L_LAYERS   23
#define NAM_A2L_HEAD_K   16
#define NAM_A2L_NWEIGHTS 1871
#define NAM_A2L_SR       48000

/* history columns per layer = (K-1)*D + BLOCK ; sum over layers (see nam_a2lite.c) */
/* ring columns + mirror of BLOCK columns per layer */
#define NAM_A2L_HIST_COLS (6331 + 2 * NAM_A2L_LAYERS * NAM_A2L_BLOCK)

typedef struct {
    float conv_w[15 * 9];           /* per tap: col-major 3x3 (index j*3+i: in j -> out i) */
    float conv_b[3];
    float mixin_w[3];
    float l1x1_w[9];                /* col-major: [b*3 + c] bottleneck b -> channel c */
    float l1x1_b[3];
    float *hist;                    /* ring, size cols*3 */
    int16_t K, D, lookback, cols;
    int16_t wpos;                   /* ring position of the next frame to write */
} nam_a2l_layer_t;

typedef struct {
    nam_a2l_layer_t L[NAM_A2L_LAYERS];
    float rechannel_w[3];
    float head_w[NAM_A2L_HEAD_K][3];
    float head_b, head_scale;
    float head_hist[(NAM_A2L_HEAD_K - 1 + 2 * NAM_A2L_BLOCK) * 3];
    int16_t head_wpos;
    /* working buffers, frame-major [f*3 + c] */
    float lin[NAM_A2L_BLOCK * 3];
    float hsum[NAM_A2L_BLOCK * 3];
    float z[NAM_A2L_BLOCK * 3];
    float hist_mem[NAM_A2L_HIST_COLS * 3];
} nam_a2l_t;

/* weights: 1871 floats in .nam order (Lite submodel). Returns 0 on success. */
int  nam_a2l_init(nam_a2l_t *m, const float *weights, int nweights);
void nam_a2l_reset(nam_a2l_t *m);                      /* clear all history */
void nam_a2l_process(nam_a2l_t *m, const float *in, float *out, int nframes); /* nframes <= NAM_A2L_BLOCK */
int  nam_a2l_receptive_field(void);                    /* samples needed to settle */
