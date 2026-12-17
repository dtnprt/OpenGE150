/* v0.6: Display-Test. Backlight PA15 (active-low), ST7789 320x240 ueber 8-Bit-8080-Bitbus:
 * D0-7 = PB2-9, CS = PB1, RESET = PB0, DC = PC13, WR = PC14, RD = PC15 (dauerhaft high).
 * Zeichnet 8 Farbbalken und ein weisses Quadrat oben links (Orientierung/Invertierung pruefen).
 * Takt HSI 8 MHz, ca. 1000 delay-Schritte = 1 ms. g_heartbeat zaehlt Frames. */
#include "gd32f103.h"

volatile uint32_t g_heartbeat;

static void delay_ms(uint32_t ms) {
    volatile uint32_t n = ms * 1000u;
    while (n--) {
        __asm__ volatile("nop");
    }
}

#define PB_RESET (1u << 0)
#define PB_CS    (1u << 1)
#define PC_DC    (1u << 13)
#define PC_WR    (1u << 14)
#define PC_RD    (1u << 15)

static inline void write_byte(uint8_t b) {
    GPIO_BSRR(GPIOB_BASE) = ((uint32_t)b << 2) | ((uint32_t)(uint8_t)~b << 18);
    GPIO_BRR(GPIOC_BASE) = PC_WR;
    GPIO_BSRR(GPIOC_BASE) = PC_WR;
}

static void cmd(uint8_t c) {
    GPIO_BRR(GPIOC_BASE) = PC_DC;
    write_byte(c);
    GPIO_BSRR(GPIOC_BASE) = PC_DC;
}

static void data(uint8_t d) {
    write_byte(d);
}

static void cmd_args(uint8_t c, const uint8_t *args, uint32_t n) {
    cmd(c);
    for (uint32_t i = 0; i < n; i++) {
        data(args[i]);
    }
}

static void lcd_init(void) {
    GPIO_BSRR(GPIOB_BASE) = PB_RESET | PB_CS;
    GPIO_BSRR(GPIOC_BASE) = PC_RD | PC_WR | PC_DC;
    delay_ms(10);
    GPIO_BRR(GPIOB_BASE) = PB_RESET;
    delay_ms(20);
    GPIO_BSRR(GPIOB_BASE) = PB_RESET;
    delay_ms(150);
    GPIO_BRR(GPIOB_BASE) = PB_CS;

    cmd(0x11);
    delay_ms(120);
    static const uint8_t b2[] = {0x0C, 0x0C, 0x00, 0x33, 0x33};
    static const uint8_t b7[] = {0x35};
    static const uint8_t m3a[] = {0x05};
    static const uint8_t m36[] = {0xB0};
    static const uint8_t bb[] = {0x1C};
    static const uint8_t c2[] = {0x01};
    static const uint8_t c3[] = {0x12};
    static const uint8_t c4[] = {0x20};
    static const uint8_t c6[] = {0x0F};
    static const uint8_t d0[] = {0xA4, 0xA2};
    static const uint8_t e0[] = {0xD0, 0x00, 0x05, 0x0D, 0x0F, 0x2B, 0x3B, 0x44, 0x4A, 0x18, 0x0F, 0x0B, 0x1F, 0x22};
    static const uint8_t e1[] = {0xD0, 0x00, 0x05, 0x0D, 0x10, 0x2B, 0x3D, 0x54, 0x50, 0x2F, 0x1F, 0x1F, 0x1F, 0x23};
    static const uint8_t rows[] = {0x00, 0x00, 0x00, 0xEF};
    static const uint8_t cols[] = {0x00, 0x00, 0x01, 0x3F};
    cmd_args(0xB2, b2, sizeof b2);
    cmd_args(0xB7, b7, sizeof b7);
    cmd_args(0x3A, m3a, sizeof m3a);
    cmd_args(0x36, m36, sizeof m36);
    cmd_args(0xBB, bb, sizeof bb);
    cmd_args(0xC2, c2, sizeof c2);
    cmd_args(0xC3, c3, sizeof c3);
    cmd_args(0xC4, c4, sizeof c4);
    cmd_args(0xC6, c6, sizeof c6);
    cmd_args(0xD0, d0, sizeof d0);
    cmd_args(0xE0, e0, sizeof e0);
    cmd_args(0xE1, e1, sizeof e1);
    cmd_args(0x2B, rows, sizeof rows);
    cmd_args(0x2A, cols, sizeof cols);
    cmd(0x29);
    delay_ms(20);
}

static const uint16_t bars[8] = {0xF800, 0x07E0, 0x001F, 0xFFFF, 0x0000, 0xFFE0, 0x07FF, 0xF81F};

static void draw_test(void) {
    cmd(0x2C);
    for (uint32_t y = 0; y < 240; y++) {
        for (uint32_t x = 0; x < 320; x++) {
            uint16_t c = bars[x / 40];
            if (x < 24 && y < 24) {
                c = 0xFFFF;
            }
            data((uint8_t)(c >> 8));
            data((uint8_t)c);
        }
    }
}

int main(void) {
    RCC_APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_IOPBEN | RCC_APB2ENR_IOPCEN | RCC_APB2ENR_AFIOEN;
    AFIO_MAPR = (AFIO_MAPR & ~(7u << 24)) | (2u << 24); /* JTAG aus, SWD an: gibt PA15, PB3, PB4 frei */

    GPIO_BRR(GPIOA_BASE) = 1u << 15; /* Backlight an (active-low) */
    GPIO_CRH(GPIOA_BASE) = (GPIO_CRH(GPIOA_BASE) & ~(0xFu << 28)) | (0x2u << 28);

    GPIO_CRL(GPIOB_BASE) = 0x33333333u;                                 /* PB0-7 Ausgang 50 MHz */
    GPIO_CRH(GPIOB_BASE) = (GPIO_CRH(GPIOB_BASE) & ~0xFFu) | 0x33u;     /* PB8, PB9 */
    GPIO_CRH(GPIOC_BASE) = (GPIO_CRH(GPIOC_BASE) & ~(0xFFFu << 20)) | (0x222u << 20); /* PC13-15, 2 MHz */

    lcd_init();
    while (1) {
        g_heartbeat++;
        draw_test();
        delay_ms(1000);
    }
}
