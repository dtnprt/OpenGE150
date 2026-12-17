#pragma once
#include <stdint.h>

typedef struct {
    uint32_t frames;
    uint32_t peak[2];
    uint32_t rx_err, tx_err;
} sai_stats_t;

/* Samples are 32-bit I2S words, audio left-justified (24 bit significant).
 * idx: 0 = SAI1, 1 = SAI2. Modify *l / *r in place.
 * This is the hook where NAM A2-Lite + IR will go later (block based). */
void audio_init(void);
void audio_process(int idx, int32_t *l, int32_t *r);
