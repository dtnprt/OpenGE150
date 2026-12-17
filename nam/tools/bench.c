#include "nam_a2lite.h"
nam_a2l_t g_model;
float g_in[NAM_A2L_BLOCK], g_out[NAM_A2L_BLOCK];
extern const float g_weights[NAM_A2L_NWEIGHTS];
volatile int g_rc;
void bench_init(void) { g_rc = nam_a2l_init(&g_model, g_weights, NAM_A2L_NWEIGHTS); }
void bench_block(void) { nam_a2l_process(&g_model, g_in, g_out, NAM_A2L_BLOCK); }
