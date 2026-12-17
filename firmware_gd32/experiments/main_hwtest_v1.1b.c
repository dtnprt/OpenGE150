/* v1.1: wie v1.0, plus ADC PC1 (ch11) / PC2 (ch12) = MASTER/PADEL-Kandidaten, Matrixtasten mit Namen.
 * v1.0: Taster-Matrix (Original-Scan: Zeilen PA7/PC5, Spalten PD2/PC4/PC12, 2 ms Wartezeit) + LED-Test:
 * oberer Encoder waehlt den Schritt, es leuchtet genau eine LED (74HC595 Bit 0-7 per SPI2-Bitbang
 * SCK PB13 / MOSI PB15 / Latch PA2, direkte LEDs PA4/PA5/PA6/PA13/PA14). Vorgaenger v0.9: ADC-Monitor.
 * Alte Beschreibung: ADC-Monitor. Rohwerte aller ADC-faehigen Pins (PA2-7, PC0-2, PC4-5; ch 2-7, 10-12, 14-15) live,
 * links die bekannten Bedienelemente. Findet Widerstandsleiter-Taster, Potis, Expression-Pedal. Vorgaenger v0.8: Durchgangssuche. Alle Kandidaten-Eingangspins als Input mit Pull-up, links Pegel + Aenderungszaehler,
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
} Pin;

typedef struct {
    Pin p;
    char label[8];
} Known;

static const Known known[] = {
    {{GPIOA_BASE, 0, "PA0"}, "ENC-O A"},  {{GPIOA_BASE, 1, "PA1"}, "ENC-O B"},  {{GPIOC_BASE, 3, "PC3"}, "BTN-O"},
    {{GPIOC_BASE, 7, "PC7"}, "ENC-U A"},  {{GPIOC_BASE, 8, "PC8"}, "ENC-U B"},  {{GPIOC_BASE, 6, "PC6"}, "BTN-U"},
    {{GPIOA_BASE, 8, "PA8"}, "FS-L"},     {{GPIOB_BASE, 11, "PB11"}, "FS-R"},
};
#define NKNOWN (sizeof(known) / sizeof(known[0]))

static const Pin cols[3] = {{GPIOD_BASE, 2, "PD2"}, {GPIOC_BASE, 4, "PC4"}, {GPIOC_BASE, 12, "PC12"}};

static uint8_t level[NKNOWN];
static uint16_t count[NKNOWN];
static uint8_t mat[6];
static uint16_t matcount[6];

static void cfg_mode(const Pin *p, uint32_t mode) {
    uint32_t sh = (p->pin & 7u) * 4u;
    if (p->pin < 8) {
        GPIO_CRL(p->base) = (GPIO_CRL(p->base) & ~(0xFu << sh)) | (mode << sh);
    } else {
        GPIO_CRH(p->base) = (GPIO_CRH(p->base) & ~(0xFu << sh)) | (mode << sh);
    }
}

static void cfg_in_pullup(const Pin *p) {
    cfg_mode(p, 0x8u);
    GPIO_BSRR(p->base) = 1u << p->pin;
}

static void cfg_out(uint32_t base, uint32_t pin) {
    Pin p = {base, (uint8_t)pin, ""};
    cfg_mode(&p, 0x3u);
}

static uint32_t read_pin(const Pin *p) {
    return (GPIO_IDR(p->base) >> p->pin) & 1u;
}

static void copy_name(char *o, const char *n) {
    uint32_t k = 0;
    while (n[k] && k < 8) {
        o[k] = n[k];
        k++;
    }
}

static void draw_line(uint32_t row, const char *label, uint32_t lvl, uint32_t n) {
    char line[16];
    for (uint32_t k = 0; k < 16; k++) {
        line[k] = 0;
    }
    for (uint32_t k = 0; k < 7; k++) {
        line[k] = ' ';
    }
    copy_name(line, label);
    line[8] = lvl ? '1' : '0';
    line[9] = ' ';
    line[10] = 'n';
    line[11] = '=';
    fmt_dec(&line[12], n % 1000, 3);
    put_str(0, row, line, lvl ? WHITE : YELLOW, BLACK);
}

static const char *const mat_label[6] = {"SAVE", "RHYTHM", "TAP", "PLAY", "EXP", "SYSTEM"};

/* 74HC595 per Bitbang an SPI2-Pins */
static void sr_send(uint8_t v) {
    GPIO_BRR(GPIOA_BASE) = 1u << 2;
    for (int b = 7; b >= 0; b--) {
        if ((v >> b) & 1u) {
            GPIO_BSRR(GPIOB_BASE) = 1u << 15;
        } else {
            GPIO_BRR(GPIOB_BASE) = 1u << 15;
        }
        GPIO_BSRR(GPIOB_BASE) = 1u << 13;
        GPIO_BRR(GPIOB_BASE) = 1u << 13;
    }
    GPIO_BSRR(GPIOA_BASE) = 1u << 2;
}

#define NSTEPS 13
static const char *const step_name[NSTEPS] = {"595 Bit 0", "595 Bit 1", "595 Bit 2", "595 Bit 3", "595 Bit 4",
                                              "595 Bit 5", "595 Bit 6", "595 Bit 7", "PA4",       "PA5",
                                              "PA6",       "PA13",      "PA14"};
static const uint8_t direct_pin[5] = {4, 5, 6, 13, 14};

static void apply_step(uint32_t s) {
    for (uint32_t k = 0; k < 5; k++) {
        GPIO_BRR(GPIOA_BASE) = 1u << direct_pin[k];
    }
    if (s < 8) {
        sr_send((uint8_t)(1u << s));
    } else {
        sr_send(0);
        GPIO_BSRR(GPIOA_BASE) = 1u << direct_pin[s - 8];
    }
}

static void draw_step(uint32_t s) {
    put_str(20, 1, "LED-TEST (Enc oben)", GREEN, BLACK);
    char t[20];
    for (uint32_t k = 0; k < 20; k++) {
        t[k] = 0;
    }
    t[0] = 'S';
    t[1] = 'c';
    t[2] = 'h';
    t[3] = 'r';
    t[4] = 'i';
    t[5] = 't';
    t[6] = 't';
    t[7] = ' ';
    fmt_dec(&t[8], s + 1, 2);
    t[10] = '/';
    fmt_dec(&t[11], NSTEPS, 2);
    put_str(20, 3, "                    ", WHITE, BLACK);
    put_str(20, 3, t, WHITE, BLACK);
    put_str(20, 5, "                    ", WHITE, BLACK);
    put_str(20, 5, step_name[s], CYAN, BLACK);
    put_str(20, 7, "Welche LED leuchtet?", WHITE, BLACK);
}

#define ADC1_BASE 0x40012400u
#define ADC_SR    REG32(ADC1_BASE + 0x00)
#define ADC_CR2   REG32(ADC1_BASE + 0x08)
#define ADC_SMPR1 REG32(ADC1_BASE + 0x0C)
#define ADC_SMPR2 REG32(ADC1_BASE + 0x10)
#define ADC_SQR1  REG32(ADC1_BASE + 0x2C)
#define ADC_SQR3  REG32(ADC1_BASE + 0x34)
#define ADC_DR    REG32(ADC1_BASE + 0x4C)

static void adc_init(void) {
    RCC_APB2ENR |= (1u << 9); /* ADC1EN */
    ADC_SMPR1 = 0x00FFFFFFu;
    ADC_SMPR2 = 0x3FFFFFFFu;
    ADC_SQR1 = 0;
    ADC_CR2 = 1u;
    delay_ms(2);
    ADC_CR2 |= (1u << 3);
    while (ADC_CR2 & (1u << 3)) {
    }
    ADC_CR2 |= (1u << 2);
    while (ADC_CR2 & (1u << 2)) {
    }
    ADC_CR2 = 1u | (7u << 17) | (1u << 20);
}

static uint32_t adc_read(uint32_t ch) {
    ADC_SQR3 = ch;
    ADC_CR2 |= (1u << 22);
    while (!(ADC_SR & (1u << 1))) {
    }
    return ADC_DR & 0xFFFu;
}

static uint16_t adc_shown[2] = {0xFFFF, 0xFFFF};

static void draw_adc(uint32_t i, uint32_t v) {
    char line[16];
    for (uint32_t k = 0; k < 16; k++) {
        line[k] = 0;
    }
    const char *n = i ? "PC2 " : "PC1 ";
    for (uint32_t k = 0; k < 4; k++) {
        line[k] = n[k];
    }
    fmt_dec(&line[4], v, 4);
    put_str(20, 9 + i, "          ", WHITE, BLACK);
    put_str(20, 9 + i, line, GREEN, BLACK);
}

static void adc_poll(void) {
    for (uint32_t i = 0; i < 2; i++) {
        uint32_t v = adc_read(11u + i);
        uint32_t d = v > adc_shown[i] ? v - adc_shown[i] : adc_shown[i] - v;
        if (adc_shown[i] == 0xFFFF || d > 30) {
            adc_shown[i] = (uint16_t)v;
            draw_adc(i, v);
        }
    }
}

int main(void) {
    RCC_APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_IOPBEN | RCC_APB2ENR_IOPCEN | RCC_APB2ENR_IOPDEN |
                   RCC_APB2ENR_AFIOEN;
    AFIO_MAPR = (AFIO_MAPR & ~(7u << 24)) | (4u << 24); /* SWD aus: gibt PA13/PA14 als LED-Pins frei */

    GPIO_BRR(GPIOA_BASE) = 1u << 15;
    GPIO_CRH(GPIOA_BASE) = (GPIO_CRH(GPIOA_BASE) & ~(0xFu << 28)) | (0x2u << 28);
    GPIO_CRL(GPIOB_BASE) = 0x33333333u;
    GPIO_CRH(GPIOB_BASE) = (GPIO_CRH(GPIOB_BASE) & ~0xFFu) | 0x33u;
    GPIO_CRH(GPIOC_BASE) = (GPIO_CRH(GPIOC_BASE) & ~(0xFFFu << 20)) | (0x222u << 20);

    /* 595 (PB13 SCK, PB15 MOSI, PA2 Latch), SPI-Flash CS PA3 inaktiv (High) */
    cfg_out(GPIOB_BASE, 13);
    cfg_out(GPIOB_BASE, 15);
    GPIO_BRR(GPIOB_BASE) = (1u << 13) | (1u << 15);
    GPIO_BSRR(GPIOA_BASE) = (1u << 2) | (1u << 3) | (1u << 7);
    cfg_out(GPIOA_BASE, 2);
    cfg_out(GPIOA_BASE, 3);
    for (uint32_t k = 0; k < 5; k++) {
        GPIO_BRR(GPIOA_BASE) = 1u << direct_pin[k];
        cfg_out(GPIOA_BASE, direct_pin[k]);
    }
    /* Matrix: Zeilen PA7/PC5 (Ausgang, Ruhe High), Spalten Pull-up-Eingang */
    cfg_out(GPIOA_BASE, 7);
    GPIO_BSRR(GPIOC_BASE) = 1u << 5;
    cfg_out(GPIOC_BASE, 5);
    for (uint32_t i = 0; i < 3; i++) {
        cfg_in_pullup(&cols[i]);
    }
    for (uint32_t i = 0; i < NKNOWN; i++) {
        cfg_in_pullup(&known[i].p);
    }

    lcd_init();
    set_window(0, 0, 320, 240);
    for (uint32_t i = 0; i < 320u * 240u; i++) {
        data(0);
        data(0);
    }
    put_str(0, 0, "GE150 HW-TEST v1.1", GREEN, BLACK);
    cfg_mode(&(Pin){GPIOC_BASE, 1, ""}, 0x0u);
    cfg_mode(&(Pin){GPIOC_BASE, 2, ""}, 0x0u);
    put_str(20, 8, "ADC (Poti/Pedal)", GREEN, BLACK);
    adc_init();
    uint32_t step = 0;
    apply_step(step);
    draw_step(step);

    for (uint32_t i = 0; i < NKNOWN; i++) {
        level[i] = (uint8_t)read_pin(&known[i].p);
        draw_line(1 + i, known[i].label, level[i], 0);
    }
    for (uint32_t i = 0; i < 6; i++) {
        mat[i] = 1;
        draw_line(9 + i, mat_label[i], 1, 0);
    }

    while (1) {
        g_heartbeat++;
        adc_poll();
        for (uint32_t i = 0; i < NKNOWN; i++) {
            uint32_t v = read_pin(&known[i].p);
            if (v != level[i]) {
                delay_ms(2);
                v = read_pin(&known[i].p);
                if (v != level[i]) {
                    level[i] = (uint8_t)v;
                    count[i]++;
                    draw_line(1 + i, known[i].label, v, count[i]);
                    if (i == 0 && v == 0) { /* oberer Encoder: A faellt, B entscheidet die Richtung */
                        if (read_pin(&known[1].p)) {
                            step = (step + 1) % NSTEPS;
                        } else {
                            step = (step + NSTEPS - 1) % NSTEPS;
                        }
                        apply_step(step);
                        draw_step(step);
                    }
                }
            }
        }

        uint8_t now[6];
        GPIO_BRR(GPIOA_BASE) = 1u << 7;
        delay_ms(2);
        for (uint32_t c = 0; c < 3; c++) {
            now[c] = (uint8_t)read_pin(&cols[c]);
        }
        GPIO_BSRR(GPIOA_BASE) = 1u << 7;
        GPIO_BRR(GPIOC_BASE) = 1u << 5;
        delay_ms(2);
        for (uint32_t c = 0; c < 3; c++) {
            now[3 + c] = (uint8_t)read_pin(&cols[c]);
        }
        GPIO_BSRR(GPIOC_BASE) = 1u << 5;
        for (uint32_t i = 0; i < 6; i++) {
            if (now[i] != mat[i]) {
                mat[i] = now[i];
                matcount[i]++;
                draw_line(9 + i, mat_label[i], now[i], matcount[i]);
            }
        }
    }
}
