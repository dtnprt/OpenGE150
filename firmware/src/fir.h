#pragma once
#ifndef FIR_MAX_TAPS
#define FIR_MAX_TAPS 1024            /* Mooer IRs are 512 samples; 1024 = 21 ms @48k */
#endif
#define FIR_BLOCK 32
#define FIR_RING (FIR_MAX_TAPS + FIR_BLOCK)

typedef struct {
    float h_rev[FIR_MAX_TAPS];
    float hist[FIR_RING + FIR_BLOCK];  /* + mirror */
    int len, wpos;
} fir_t;

void fir_init(fir_t *f);
void fir_set_ir(fir_t *f, const float *h, int len);
void fir_process(fir_t *f, const float *in, float *out, int n);   /* n multiple of 8, <= FIR_BLOCK */
