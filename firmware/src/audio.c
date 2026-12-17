#include "audio.h"

/* ROUTE_MODE 0: each SAI loops its own input to its own output (safe default)
 * ROUTE_MODE 1: SAI1 input (L) is sent to every output - use once you know where the guitar is */
#ifndef ROUTE_MODE
#define ROUTE_MODE 0
#endif

#define GAIN_Q16 65536   /* 1.0 */

static volatile int32_t g_last_in;

void audio_init(void) { }

static inline int32_t sat_gain(int32_t x)
{
    int64_t y = ((int64_t)x * GAIN_Q16) >> 16;
    if (y > 0x7FFFFFFF) y = 0x7FFFFFFF;
    if (y < -0x7FFFFFFF - 1) y = -0x7FFFFFFF - 1;
    return (int32_t)y;
}

__attribute__((section(".ramfunc")))
void audio_process(int idx, int32_t *l, int32_t *r)
{
#if ROUTE_MODE == 1
    if (idx == 0) g_last_in = *l;
    *l = *r = sat_gain(g_last_in);
#else
    (void)idx;
    *l = sat_gain(*l);
    *r = sat_gain(*r);
#endif
}
