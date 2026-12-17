/* GE150 custom firmware - step 1: audio passthrough + diagnostics
 *
 * Hardware facts taken from Mooer stock firmware V1.3.8 (see HARDWARE.md):
 *  - SAI1 master: MCLK on GPIO_SD_B1_03, RX AD_B1_12, TX AD_B1_13, BCLK AD_B1_14, SYNC AD_B1_15
 *    I2S, 2 x 32-bit slots, 44.1 kHz, MCLK = PLL4 (722.5344 MHz) / 64 = 11.2896 MHz
 *  - SAI2 slave (clocks come from outside), pins AD_B0_04/05/08/09/10,
 *    device behind it is reset via GPIO2_IO31 (B1_15) before init
 *  - GPIO2_IO30 (B1_14) = heartbeat LED, GPIO1_IO25 (AD_B1_09) driven high at boot
 *  - LPUART5 on GPIO_B1_12 (TX) / B1_13 (RX), 115200 8N1 = the line to the GD32 (USART1 PA10/PA9).
 *    Stock firmware also printf()s debug text on it. Tap it at GD32 pin 43 (PA10) with the Pico RX.
 *
 * Audio path: every SAI loops its RX back to its TX with a gain (ROUTE_MODE 0).
 * The UART prints peak levels of every input slot twice per second, so you can
 * see which SAI/slot carries the guitar.
 */
#include <stdint.h>
#include "rt1052.h"
#include "audio.h"
#include "nam_a2lite.h"
#include "chain.h"
#include "bridge.h"
#include "rtt.h"

#ifndef NAM_MODE
#define NAM_MODE 0            /* 1: SAI1 at 48 kHz, input L -> NAM A2-Lite -> outputs L+R */
#endif
#ifndef NAM_IN_GAIN_DB
#define NAM_IN_GAIN_DB 0.0f
#endif
#ifndef NAM_OUT_GAIN_DB
#define NAM_OUT_GAIN_DB -6.0f
#endif

#ifndef CPU_600MHZ
#define CPU_600MHZ 1          /* replicate stock clock setup (DCDC 1.25 V, PLL1 1200 MHz / 2) */
#endif

/* ------------------------------------------------------------------ helpers */
static void delay_cycles(uint32_t n) { uint32_t s = REG32(DWT_CYCCNT); while ((REG32(DWT_CYCCNT) - s) < n) { } }

static void iomux(int pad, uint32_t mux, uint32_t padcfg)
{
    REG32(IOMUX_MUX(pad)) = mux;
    REG32(IOMUX_PAD(pad)) = padcfg;
}

/* ------------------------------------------------------------------ clocks */
static void clock_init(void)
{
    for (int i = 0; i <= 6; i++) REG32(CCM_CCGR(i)) = 0xFFFFFFFFu;   /* all clock gates on (reset default) */

#if CPU_600MHZ
    /* core -> periph_clk2 (24 MHz OSC) while PLL1 is reconfigured */
    REG32(CCM_CBCMR) = (REG32(CCM_CBCMR) & ~(3u << 12)) | (1u << 12);
    REG32(CCM_CBCDR) |= (1u << 25);
    while (REG32(CCM_BASE + 0x48) & (1u << 5)) { }
    /* DCDC target 1.25 V (value used by Mooer) */
    REG32(0x4008000C) = (REG32(0x4008000C) & ~0x1Fu) | 0x12u;
    while (!(REG32(0x40080000) & (1u << 31))) { }
    /* PLL1 (ARM) = 24 MHz * 100 / 2 = 1200 MHz */
    REG32(ANA_PLL_ARM) = (1u << 13) | 100u;
    while (!(REG32(ANA_PLL_ARM) & (1u << 31))) { }
    /* PLL2 528 MHz (normally already running for SEMC/FlexSPI) */
    if (!(REG32(ANA_PLL_SYS) & (1u << 31))) {
        REG32(ANA_PLL_SYS) = (1u << 13) | 1u;
        while (!(REG32(ANA_PLL_SYS) & (1u << 31))) { }
    }
    REG32(CCM_BASE + 0x10) = 1;                       /* CACRR: ARM_PODF /2 -> 600 MHz */
    while (REG32(CCM_BASE + 0x48) & (1u << 16)) { }
    REG32(CCM_CBCDR) = (REG32(CCM_CBCDR) & ~((7u << 10) | (3u << 8))) | (3u << 8); /* AHB /1, IPG /4 */
    while (REG32(CCM_BASE + 0x48) & (1u << 1)) { }
    REG32(CCM_CBCMR) = (REG32(CCM_CBCMR) & ~(3u << 18)) | (3u << 18);             /* pre_periph = PLL1/ARM_PODF */
    REG32(CCM_CBCDR) &= ~(1u << 25);                                               /* periph = pre_periph */
    while (REG32(CCM_BASE + 0x48) & (1u << 5)) { }
#endif

    /* PLL3 (USB1, 480 MHz) for the UART root - only start it if the ROM did not */
    if (!(REG32(ANA_PLL_USB1) & (1u << 31))) {
        REG32(ANA_PLL_USB1) = (1u << 12) | (1u << 13) | (1u << 6);
        while (!(REG32(ANA_PLL_USB1) & (1u << 31))) { }
    }
    REG32(CCM_CSCDR1) &= ~0x7Fu;                      /* UART root = pll3_80m / 1 = 80 MHz */

#if NAM_MODE
    /* PLL4 = 24 MHz * (32 + 768/1000) = 786.432 MHz -> /64 = 12.288 MHz MCLK = 256 x 48 kHz */
    const uint32_t pll_div = 32, pll_num = 768, pll_den = 1000;
#else
    /* PLL4 = 24 MHz * (30 + 66/625) = 722.5344 MHz -> /64 = 11.2896 MHz = 256 x 44.1 kHz (identical to stock) */
    const uint32_t pll_div = 30, pll_num = 66, pll_den = 625;
#endif
    REG32(ANA_PLL_AUDIO) = (REG32(ANA_PLL_AUDIO) & ~(3u << 14)) | (1u << 16);     /* bypass */
    REG32(ANA_PLL_AUDIO_NUM) = pll_num;
    REG32(ANA_PLL_AUDIO_DEN) = pll_den;
    REG32(ANA_PLL_AUDIO) = (1u << 16) | (1u << 13) | (2u << 19) | pll_div;
    while (!(REG32(ANA_PLL_AUDIO) & (1u << 31))) { }
    REG32(ANA_PLL_AUDIO) &= ~(1u << 16);                                          /* leave bypass */
    REG32(ANA_MISC2) &= ~((1u << 15) | (1u << 23));                               /* audio post div /1 */

    /* SAI1 root: PLL4 / 1 / 64 = 11.2896 MHz ; SAI2 root: PLL4 / 1 / 60 (as stock, only used for the bus) */
    REG32(CCM_CSCMR1) = (REG32(CCM_CSCMR1) & ~((3u << 10) | (3u << 12))) | (2u << 10) | (2u << 12);
    REG32(CCM_CS1CDR) = (REG32(CCM_CS1CDR) & ~0x1FFu) | (0u << 6) | 63u;
    REG32(CCM_CS2CDR) = (REG32(CCM_CS2CDR) & ~0x1FFu) | (0u << 6) | 59u;
}

/* ------------------------------------------------------------------ UART */
static void uart_init(void)
{
    /* LPUART5 exactly as stock: B1_12 ALT1 (TX), B1_13 ALT1 (RX), select inputs 0x54C / 0x548 */
    iomux(PAD_B1(12), 1, 0x10B0); REG32(IOMUX_SEL(0x54C)) = 1;
    iomux(PAD_B1(13), 1, 0x10B0); REG32(IOMUX_SEL(0x548)) = 1;
    REG32(DBG_UART + LPUART_CTRL) = 0;
    REG32(DBG_UART + LPUART_BAUD) = (15u << 24) | 43u;   /* 80 MHz / (16 * 43) = 116279 Bd (+0.9 %) */
    REG32(DBG_UART + LPUART_CTRL) = (1u << 19) | (1u << 18);
}
void uart_putc(char c)
{
    rtt_write(&c, 1);
#if NAM_MODE
    return;                         /* LPUART5 is the GD32 link in NAM builds: no text on it */
#endif
    while (!(REG32(DBG_UART + LPUART_STAT) & (1u << 23))) { }
    REG32(DBG_UART + LPUART_DATA) = (uint8_t)c;
}
void uart_puts(const char *s) { while (*s) { if (*s == '\n') uart_putc('\r'); uart_putc(*s++); } }
void uart_hex(uint32_t v) { for (int i = 28; i >= 0; i -= 4) uart_putc("0123456789ABCDEF"[(v >> i) & 0xF]); }
void uart_dec(int32_t v)
{
    char b[12]; int i = 0; uint32_t u = v < 0 ? -(uint32_t)v : (uint32_t)v;
    if (v < 0) uart_putc('-');
    do { b[i++] = '0' + u % 10; u /= 10; } while (u);
    while (i) uart_putc(b[--i]);
}

/* peak (24-bit magnitude) -> approx dBFS, 6 dB steps refined by mantissa */
static int peak_to_db(uint32_t pk)
{
    if (pk == 0) return -144;
    int msb = 31 - __builtin_clz(pk);              /* full scale 24 bit -> msb 23 */
    uint32_t frac = (pk << (31 - msb)) >> 27;      /* 4 fraction bits 0..15 of the next octave */
    return (msb - 23) * 6 - 6 + (int)((frac * 6) >> 4);
}

/* ------------------------------------------------------------------ GPIO */
static void gpio_init(void)
{
    iomux(PAD_B1(14), 5, 0x10B0);                   /* GPIO2_IO30 heartbeat LED */
    iomux(PAD_B1(15), 5, 0x10B0);                   /* GPIO2_IO31 reset for SAI2 device */
    iomux(PAD_AD_B1(9), 5, 0x10B0);                 /* GPIO1_IO25 */
    REG32(GPIO2_BASE + GPIO_DR_SET) = (1u << 30) | (1u << 31);
    REG32(GPIO1_BASE + GPIO_DR_SET) = (1u << 25);
    REG32(GPIO2_BASE + GPIO_GDIR) |= (1u << 30) | (1u << 31);
    REG32(GPIO1_BASE + GPIO_GDIR) |= (1u << 25);
}

/* ------------------------------------------------------------------ SAI */
static void sai_pins(void)
{
    /* SAI1 - values exactly as stock BOARD_InitPins (ALT3 + SION, pad 0x10B0) */
    iomux(PAD_SD_B1(3),  0x13, 0x10B0); REG32(IOMUX_SEL(0x58C)) = 0;   /* MCLK    */
    iomux(PAD_AD_B1(12), 0x13, 0x10B0); REG32(IOMUX_SEL(0x594)) = 1;   /* RX_DATA0 */
    iomux(PAD_AD_B1(13), 0x13, 0x10B0);                                /* TX_DATA0 */
    iomux(PAD_AD_B1(14), 0x13, 0x10B0); REG32(IOMUX_SEL(0x5A8)) = 1;   /* TX_BCLK */
    iomux(PAD_AD_B1(15), 0x13, 0x10B0); REG32(IOMUX_SEL(0x5AC)) = 1;   /* TX_SYNC */
    /* SAI2 */
    iomux(PAD_AD_B0(10), 0x13, 0x10B0); REG32(IOMUX_SEL(0x5B0)) = 1;   /* MCLK    */
    iomux(PAD_AD_B0(8),  0x13, 0x10B0); REG32(IOMUX_SEL(0x5B8)) = 1;   /* RX_DATA0 */
    iomux(PAD_AD_B0(9),  0x13, 0x10B0);                                /* TX_DATA0 */
    iomux(PAD_AD_B0(5),  0x13, 0x10B0); REG32(IOMUX_SEL(0x5C0)) = 1;   /* TX_BCLK */
    iomux(PAD_AD_B0(4),  0x13, 0x10B0); REG32(IOMUX_SEL(0x5C4)) = 1;   /* TX_SYNC */
}

static void sai_setup(uint32_t base, int master)
{
    REG32(base + SAI_TCSR) = 0;
    REG32(base + SAI_RCSR) = 0;
    REG32(base + SAI_TCSR) = SAI_CSR_SR; REG32(base + SAI_TCSR) = 0;
    REG32(base + SAI_RCSR) = SAI_CSR_SR; REG32(base + SAI_RCSR) = 0;

    /* register values as written by the stock firmware (logged via emulation) */
    REG32(base + SAI_TCR1) = 16;                              /* FIFO watermark */
    REG32(base + SAI_TCR2) = master ? 0x07000001u             /* async, MCLK1, BCLK out, /4 -> 2.8224 MHz */
                                    : 0x02000000u;            /* async, BCLK in */
    REG32(base + SAI_TCR3) = 0x00010000u;                     /* channel 0 */
    REG32(base + SAI_TCR4) = master ? 0x00011F1Bu : 0x00011F1Au; /* 2 slots, 32 bit sync, MSB first, I2S */
    REG32(base + SAI_TCR5) = 0x1F1F1F00u;                     /* 32 bit words */
    REG32(base + SAI_TMR)  = 0;
    REG32(base + SAI_RCR1) = 16;
    REG32(base + SAI_RCR2) = master ? 0x47000001u : 0x42000000u; /* RX synchronous to TX */
    REG32(base + SAI_RCR3) = 0x00010000u;
    REG32(base + SAI_RCR4) = master ? 0x00011F1Bu : 0x00011F1Au;
    REG32(base + SAI_RCR5) = 0x1F1F1F00u;
    REG32(base + SAI_RMR)  = 0;

    REG32(base + SAI_TCSR) = SAI_CSR_FR;
    REG32(base + SAI_RCSR) = SAI_CSR_FR;
    for (int i = 0; i < 16; i++) REG32(base + SAI_TDR0) = 0;   /* prime TX FIFO (8 frames) */

    /* RX synchronous -> enable RX first, then TX. RX FIFO request interrupt drives the audio. */
    REG32(base + SAI_RCSR) = SAI_CSR_TE | SAI_CSR_FRIE | SAI_CSR_FEF;
    REG32(base + SAI_TCSR) = SAI_CSR_TE | SAI_CSR_FEF;
}

static void sai_init(void)
{
    sai_pins();
    REG32(IOMUXC_GPR1) = (REG32(IOMUXC_GPR1) & ~(1u << 20)) | (1u << 19);  /* SAI1 MCLK out, SAI2 MCLK in */

    /* reset pulse for the device on SAI2, exactly like stock: 1 -> 0 -> 1 with ~100 ms */
    REG32(GPIO2_BASE + GPIO_DR_SET) = (1u << 31); delay_cycles(60000000);
    REG32(GPIO2_BASE + GPIO_DR_CLR) = (1u << 31); delay_cycles(60000000);
    REG32(GPIO2_BASE + GPIO_DR_SET) = (1u << 31); delay_cycles(60000000);

    sai_setup(SAI2_BASE, 0);
    sai_setup(SAI1_BASE, 1);
    REG8(NVIC_IPR(IRQ_SAI1)) = 0x20;   /* Byte-Zugriff: IPR ist byteweise, 32-Bit auf ungerader Adresse = UsageFault */
    REG8(NVIC_IPR(IRQ_SAI2)) = 0x20;
    REG32(NVIC_ISER(IRQ_SAI1 / 32)) = (1u << (IRQ_SAI1 % 32)) | (1u << (IRQ_SAI2 % 32));
}

/* ------------------------------------------------------------------ audio ISR */
volatile sai_stats_t g_sai[2];

#if NAM_MODE
/* SAI1 ISR <-> PendSV block processing, single producer / single consumer rings */
#define RING 256                                   /* frames, power of 2 */
static int32_t in_ring[RING];
static int32_t out_ring[RING], out_ring_r[RING];
static volatile uint32_t in_w, in_r, out_w, out_r;
static volatile uint32_t g_underrun, g_overrun, g_blocks, g_cyc_sum, g_cyc_max;
static volatile uint32_t g_pub_avg, g_pub_max;          /* Rechenlast des letzten Fensters (1024 Blocks, ~0,7 s), in Zyklen je Block */

/* fuer das Upload-Protokoll (INFO): Last in % von 600 MHz / 48 kHz * 32 Frames */
void rt_load(uint8_t *avg_pct, uint8_t *max_pct, uint16_t *under, uint16_t *over)
{
    const uint32_t budget = 600000000u / 48000u * NAM_A2L_BLOCK;
    uint32_t a = g_pub_avg * 100u / budget, m = g_pub_max * 100u / budget;
    *avg_pct = (uint8_t)(a > 255 ? 255 : a); *max_pct = (uint8_t)(m > 255 ? 255 : m);
    *under = (uint16_t)(g_underrun > 65535 ? 65535 : g_underrun); *over = (uint16_t)(g_overrun > 65535 ? 65535 : g_overrun);
}
static float g_in_gain, g_out_gain;

static float db_to_lin(float db)               /* small, no libm: 10^(db/20) via exp2 polynomial */
{
    float x = db * 0.16609640474f;             /* log2(10)/20 */
    int i = (int)(x < 0 ? x - 1 : x); float f = x - (float)i;
    float p = 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * 0.0096181f)));
    union { float f; uint32_t u; } v = { .f = p }; v.u += (uint32_t)(i << 23); return v.f;
}

__attribute__((section(".ramfunc"))) void PendSV_Handler(void)
{
    static float xin[NAM_A2L_BLOCK], yout[NAM_A2L_BLOCK], youtr[NAM_A2L_BLOCK];
    while (((in_w - in_r) & 0xFFFFFFFFu) >= NAM_A2L_BLOCK) {
        uint32_t t0 = REG32(DWT_CYCCNT);
        for (int i = 0; i < NAM_A2L_BLOCK; i++)
            xin[i] = (float)in_ring[(in_r + i) & (RING - 1)] * (g_in_gain / 2147483648.0f);
        in_r += NAM_A2L_BLOCK;
        chain_process(xin, yout, youtr, NAM_A2L_BLOCK);
        for (int i = 0; i < NAM_A2L_BLOCK; i++) {
            float y = yout[i];
            if (y > 0.999f) y = 0.999f;
            if (y < -0.999f) y = -0.999f;
            float yr = youtr[i];
            if (yr > 0.999f) yr = 0.999f;
            if (yr < -0.999f) yr = -0.999f;
            if ((out_w - out_r) < RING) { out_ring[out_w & (RING - 1)] = (int32_t)(y * 2147483648.0f); out_ring_r[out_w & (RING - 1)] = (int32_t)(yr * 2147483648.0f); out_w++; }
            else g_overrun++;
        }
        uint32_t dt = REG32(DWT_CYCCNT) - t0;
        g_cyc_sum += dt; if (dt > g_cyc_max) g_cyc_max = dt; g_blocks++;
        if (g_blocks >= 1024u) { g_pub_avg = g_cyc_sum / g_blocks; g_pub_max = g_cyc_max; g_cyc_sum = 0; g_blocks = 0; g_cyc_max = 0; }
    }
}
#endif

static inline uint32_t fifo_level(uint32_t fr) { return ((fr >> 16) - fr) & 0x3Fu; }

__attribute__((section(".ramfunc"), noinline))
static void sai_service(uint32_t base, int idx)
{
    volatile sai_stats_t *st = &g_sai[idx];
    uint32_t rcsr = REG32(base + SAI_RCSR);
    uint32_t tcsr = REG32(base + SAI_TCSR);
    if (rcsr & SAI_CSR_FEF) { REG32(base + SAI_RCSR) = rcsr; st->rx_err++; }   /* w1c FEF */
    if (tcsr & SAI_CSR_FEF) { REG32(base + SAI_TCSR) = tcsr; st->tx_err++; }

    uint32_t n_rx = fifo_level(REG32(base + SAI_RFR0));
    uint32_t n_tx = 32u - fifo_level(REG32(base + SAI_TFR0));
    /* RX immer vollstaendig leeren (sonst bleibt FRF gesetzt und der IRQ feuert endlos, Haupt-Loop verhungert);
     * geschrieben wird nur, solange im TX-FIFO Platz ist. */
    uint32_t n = n_rx & ~1u;
    uint32_t space = n_tx;

    for (uint32_t i = 0; i < n; i += 2) {
        int32_t l = (int32_t)REG32(base + SAI_RDR0);
        int32_t r = (int32_t)REG32(base + SAI_RDR0);
        uint32_t al = (uint32_t)(l < 0 ? -l : l) >> 8, ar = (uint32_t)(r < 0 ? -r : r) >> 8;
        if (al > st->peak[0]) st->peak[0] = al;
        if (ar > st->peak[1]) st->peak[1] = ar;
#if NAM_MODE
        if (idx == 0) {
            if ((in_w - in_r) < RING) { in_ring[in_w & (RING - 1)] = l; in_w++; } else g_overrun++;
            if (space < 2u) continue;                                  /* TX voll: Eingang verwerfen, Ausgang nicht anfassen */
            if (out_w != out_r) { l = out_ring[out_r & (RING - 1)]; r = out_ring_r[out_r & (RING - 1)]; out_r++; } else { l = r = 0; g_underrun++; }
        } else
#endif
        {
            audio_process(idx, &l, &r);
            if (space < 2u) continue;
        }
        REG32(base + SAI_TDR0) = (uint32_t)l;
        REG32(base + SAI_TDR0) = (uint32_t)r;
        space -= 2u;
    }
    st->frames += n >> 1;
#if NAM_MODE
    if (idx == 0 && (in_w - in_r) >= NAM_A2L_BLOCK) REG32(0xE000ED04) = (1u << 28);   /* pend PendSV */
#endif
}

__attribute__((section(".ramfunc"))) void SAI1_IRQHandler(void) { sai_service(SAI1_BASE, 0); }
__attribute__((section(".ramfunc"))) void SAI2_IRQHandler(void) { sai_service(SAI2_BASE, 1); }

/* ------------------------------------------------------------------ main */
int main(void)
{
    rtt_init();
    REG32(DEMCR) |= (1u << 24);       /* DWT cycle counter */
    REG32(DWT_CYCCNT) = 0;
    REG32(DWT_CTRL) |= 1u;

    clock_init();
    gpio_init();
    uart_init();

    uart_puts(NAM_MODE ? "\n\n=== GE150 custom firmware v0.5: NAM + GD32 bridge ===\n" : "\n\n=== GE150 custom firmware v0.5: passthrough ===\n");
    uart_puts("CBCDR="); uart_hex(REG32(CCM_CBCDR));
    uart_puts(" CBCMR="); uart_hex(REG32(CCM_CBCMR));
    uart_puts(" PLL_ARM="); uart_hex(REG32(ANA_PLL_ARM));
    uart_puts(" PLL_AUDIO="); uart_hex(REG32(ANA_PLL_AUDIO));
    uart_puts("\n");

    audio_init();
#if NAM_MODE
    g_in_gain = db_to_lin(NAM_IN_GAIN_DB);
    g_out_gain = db_to_lin(NAM_OUT_GAIN_DB);
    chain_init();
    uart_puts("NAM A2-Lite: kein Modell eingebaut (Bypass bis Paket geladen)");
    uart_puts("  48 kHz, block "); uart_dec(NAM_A2L_BLOCK); uart_puts("\n");
    for (int i = 0; i < NAM_A2L_BLOCK; i++) { out_ring[i] = 0; out_ring_r[i] = 0; } out_w = NAM_A2L_BLOCK;  /* latency cushion */
    REG32(0xE000ED20) = (REG32(0xE000ED20) & ~(0xFFu << 16)) | (0xF0u << 16);       /* PendSV lowest prio */
#endif
    sai_init();
    uart_puts("SAI1 (master) + SAI2 (slave) running\n");
#if NAM_MODE
    bridge_init();
    uart_puts("GD32 bridge active (LPUART5), debug output via RTT\n");
#endif

    uint32_t last_frames = 0, last_cyc = REG32(DWT_CYCCNT);
    for (;;) {
#if NAM_MODE
        bridge_poll();
#endif
        /* report every 22050 SAI1 frames (0.5 s), or every ~0.5 s by cycle counter if SAI1 is dead */
        uint32_t f = g_sai[0].frames;
        uint32_t now = REG32(DWT_CYCCNT);
        if ((f - last_frames) >= (NAM_MODE ? 24000u : 22050u) || (now - last_cyc) >= 300000000u) {
            last_frames = f; last_cyc = now;
            REG32(GPIO2_BASE + GPIO_DR_TOG) = (1u << 30);
            for (int s = 0; s < 2; s++) {
                uart_puts(s ? "  | SAI2 f=" : "SAI1 f=");
                uart_dec((int32_t)g_sai[s].frames);
                uart_puts(" L="); uart_dec(peak_to_db(g_sai[s].peak[0]));
                uart_puts("dB R="); uart_dec(peak_to_db(g_sai[s].peak[1]));
                uart_puts("dB err="); uart_dec((int32_t)(g_sai[s].rx_err + g_sai[s].tx_err));
                g_sai[s].peak[0] = g_sai[s].peak[1] = 0;
            }
#if NAM_MODE
            if (g_pub_avg) {
                const uint32_t budget = 600000000u / 48000u * NAM_A2L_BLOCK;
                uart_puts("  | NAM cpu avg="); uart_dec((int32_t)(g_pub_avg * 100u / budget));
                uart_puts("% max="); uart_dec((int32_t)(g_pub_max * 100u / budget));
                uart_puts("% under="); uart_dec((int32_t)g_underrun);
                uart_puts(" over="); uart_dec((int32_t)g_overrun);
                uart_puts(" | gd32 frames="); uart_dec((int32_t)g_bridge.frames);
                uart_puts(" junk="); uart_dec((int32_t)g_bridge.junk);
            }
#endif
            uart_puts("\n");
        }
    }
}
