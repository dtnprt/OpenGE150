/* v0.7: Eingabetest. Alle Kandidaten-Eingangspins als Input mit Pull-up, links Pegel + Aenderungszaehler,
 * rechts Ereignislog (neueste unten). Taster/Fussschalter/Encoder bedienen -> Pin-Zuordnung ablesen.
 * Display wie v0.6 (Backlight PA15 active-low, ST7789 Bitbang), Text per 8x16-Font (40x15 Zeichen). */
#include "font8x16.h"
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
    cmd(0x29);
    delay_ms(20);
}

static void set_window(uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    uint32_t x1 = x + w - 1, y1 = y + h - 1;
    cmd(0x2A);
    data(x >> 8); data(x); data(x1 >> 8); data(x1);
    cmd(0x2B);
    data(y >> 8); data(y); data(y1 >> 8); data(y1);
    cmd(0x2C);
}

static void fill_rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c) {
    set_window(x, y, w, h);
    for (uint32_t i = 0; i < w * h; i++) {
        data(c >> 8);
        data(c);
    }
}

#define WHITE  0xFFFFu
#define BLACK  0x0000u
#define YELLOW 0xFFE0u
#define GREEN  0x07E0u
#define CYAN   0x07FFu

/* Zeichen an Textposition (col 0..39, row 0..14) */
static void put_char(uint32_t col, uint32_t row, char ch, uint16_t fg, uint16_t bg) {
    if (ch < 32 || ch > 126) {
        ch = '?';
    }
    const unsigned char *g = font8x16[ch - 32];
    set_window(col * 8, row * 16, 8, 16);
    for (uint32_t y = 0; y < 16; y++) {
        for (uint32_t x = 0; x < 8; x++) {
            uint16_t c = (g[y] & (0x80u >> x)) ? fg : bg;
            data(c >> 8);
            data(c);
        }
    }
}

static void put_str(uint32_t col, uint32_t row, const char *s, uint16_t fg, uint16_t bg) {
    while (*s && col < 40) {
        put_char(col++, row, *s++, fg, bg);
    }
}

/* Dezimal mit fester Breite, links mit '0' aufgefuellt */
static void fmt_dec(char *o, uint32_t v, uint32_t digits) {
    for (uint32_t i = digits; i-- > 0;) {
        o[i] = '0' + (v % 10);
        v /= 10;
    }
}

static void fmt_hex(char *o, uint32_t v, uint32_t digits) {
    for (uint32_t i = digits; i-- > 0;) {
        o[i] = "0123456789ABCDEF"[v & 15];
        v >>= 4;
    }
}

typedef struct {
    uint32_t base;
    uint8_t pin;
    char name[5];
} InPin;

static const InPin ins[] = {
    {GPIOA_BASE, 0, "PA0"},  {GPIOA_BASE, 1, "PA1"},  {GPIOA_BASE, 8, "PA8"},  {GPIOB_BASE, 11, "PB11"},
    {GPIOC_BASE, 3, "PC3"},  {GPIOC_BASE, 4, "PC4"},  {GPIOC_BASE, 6, "PC6"},  {GPIOC_BASE, 7, "PC7"},
    {GPIOC_BASE, 8, "PC8"},  {GPIOC_BASE, 12, "PC12"}, {GPIOD_BASE, 2, "PD2"},
};
#define NIN (sizeof(ins) / sizeof(ins[0]))
#define LOG_ROWS 11

static uint8_t level[NIN];
static uint16_t count[NIN];

static void pin_name(char *o, uint32_t i) {
    /* "PA0 " / "PB11" in 4 Zeichen */
    const char *n = ins[i].name;
    uint32_t k = 0;
    while (n[k] && k < 4) {
        o[k] = n[k];
        k++;
    }
    while (k < 4) {
        o[k++] = ' ';
    }
}

static void draw_row(uint32_t i) {
    char line[16];
    for (uint32_t k = 0; k < 16; k++) {
        line[k] = 0;
    }
    pin_name(line, i);
    line[4] = ' ';
    line[5] = level[i] ? '1' : '0';
    line[6] = ' ';
    line[7] = 'n';
    line[8] = '=';
    fmt_dec(&line[9], count[i] % 1000, 3);
    put_str(0, 2 + i, line, level[i] ? WHITE : YELLOW, BLACK);
}

static char logbuf[LOG_ROWS][20];
static uint32_t log_n;

static void draw_log(void) {
    for (uint32_t r = 0; r < LOG_ROWS; r++) {
        put_str(20, 2 + r, "                    ", WHITE, BLACK);
        put_str(20, 2 + r, logbuf[r], CYAN, BLACK);
    }
}

static void log_event(uint32_t i, uint32_t newlevel) {
    for (uint32_t r = 0; r + 1 < LOG_ROWS; r++) {
        for (uint32_t k = 0; k < 20; k++) {
            logbuf[r][k] = logbuf[r + 1][k];
        }
    }
    char *l = logbuf[LOG_ROWS - 1];
    for (uint32_t k = 0; k < 20; k++) {
        l[k] = 0;
    }
    l[0] = '#';
    fmt_dec(&l[1], ++log_n % 1000, 3);
    l[4] = ' ';
    pin_name(&l[5], i);
    l[9] = ' ';
    l[10] = newlevel ? '1' : '0';
    l[11] = '>';
    l[12] = newlevel ? 'H' : 'L';
}

static uint32_t read_in(uint32_t i) {
    return (GPIO_IDR(ins[i].base) >> ins[i].pin) & 1u;
}

static void cfg_in_pullup(const InPin *p) {
    uint32_t sh = (p->pin & 7u) * 4u;
    if (p->pin < 8) {
        GPIO_CRL(p->base) = (GPIO_CRL(p->base) & ~(0xFu << sh)) | (0x8u << sh);
    } else {
        GPIO_CRH(p->base) = (GPIO_CRH(p->base) & ~(0xFu << sh)) | (0x8u << sh);
    }
    GPIO_BSRR(p->base) = 1u << p->pin; /* ODR=1 -> Pull-up */
}

int main(void) {
    RCC_APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_IOPBEN | RCC_APB2ENR_IOPCEN | RCC_APB2ENR_IOPDEN |
                   RCC_APB2ENR_AFIOEN;
    AFIO_MAPR = (AFIO_MAPR & ~(7u << 24)) | (2u << 24); /* JTAG aus, SWD an: gibt PA15, PB3, PB4 frei */

    GPIO_BRR(GPIOA_BASE) = 1u << 15; /* Backlight an (active-low) */
    GPIO_CRH(GPIOA_BASE) = (GPIO_CRH(GPIOA_BASE) & ~(0xFu << 28)) | (0x2u << 28);

    GPIO_CRL(GPIOB_BASE) = 0x33333333u;
    GPIO_CRH(GPIOB_BASE) = (GPIO_CRH(GPIOB_BASE) & ~0xFFu) | 0x33u;
    GPIO_CRH(GPIOC_BASE) = (GPIO_CRH(GPIOC_BASE) & ~(0xFFFu << 20)) | (0x222u << 20);

    for (uint32_t i = 0; i < NIN; i++) {
        cfg_in_pullup(&ins[i]);
    }

    lcd_init();
    set_window(0, 0, 320, 240);
    for (uint32_t i = 0; i < 320u * 240u; i++) {
        data(0);
        data(0);
    }

    put_str(0, 0, "GE150 EINGABETEST v0.7", GREEN, BLACK);
    put_str(0, 1, "Pin     n=Aenderungen | Log", WHITE, BLACK);
    delay_ms(300);
    for (uint32_t i = 0; i < NIN; i++) {
        level[i] = (uint8_t)read_in(i);
        draw_row(i);
    }

    while (1) {
        g_heartbeat++;
        int changed = 0;
        for (uint32_t i = 0; i < NIN; i++) {
            uint32_t v = read_in(i);
            if (v != level[i]) {
                delay_ms(2);           /* grobes Entprellen */
                v = read_in(i);
                if (v != level[i]) {
                    level[i] = (uint8_t)v;
                    count[i]++;
                    log_event(i, v);
                    draw_row(i);
                    changed = 1;
                }
            }
        }
        if (changed) {
            draw_log();
        }
    }
}
