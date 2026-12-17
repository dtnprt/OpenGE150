#pragma once
#include <stdint.h>
typedef struct { uint32_t frames, junk, rx_overrun, ir_uploads; } bridge_stats_t;
extern volatile bridge_stats_t g_bridge;
void bridge_init(void);
void bridge_poll(void);
void bridge_inject(const uint8_t *b, int n);
void LPUART5_IRQHandler(void);
