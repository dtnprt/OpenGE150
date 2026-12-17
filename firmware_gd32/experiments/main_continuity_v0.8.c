/* v0.8: Eingabetest + Durchgangssuche (Matrix/Sensor-Suche). Vorgaenger v0.7: Eingabetest. Alle Kandidaten-Eingangspins als Input mit Pull-up, links Pegel + Aenderungszaehler,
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

/* Bekannte Bedienelemente (Eingang, Pull-up, aktiv Low) */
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

/* Durchgangssuche: alle uebrigen nutzbaren Pins (ohne Display/Backlight/Bekannte) */
static const Pin sc[] = {
    {GPIOA_BASE, 2, "PA2"},   {GPIOA_BASE, 3, "PA3"},   {GPIOA_BASE, 4, "PA4"},   {GPIOA_BASE, 5, "PA5"},
    {GPIOA_BASE, 6, "PA6"},   {GPIOA_BASE, 7, "PA7"},   {GPIOB_BASE, 10, "PB10"}, {GPIOB_BASE, 12, "PB12"},
    {GPIOC_BASE, 0, "PC0"},   {GPIOC_BASE, 4, "PC4"},   {GPIOC_BASE, 5, "PC5"},   {GPIOC_BASE, 9, "PC9"},
    {GPIOC_BASE, 10, "PC10"}, {GPIOC_BASE, 11, "PC11"}, {GPIOC_BASE, 12, "PC12"}, {GPIOD_BASE, 2, "PD2"},
};
#define NSC (sizeof(sc) / sizeof(sc[0]))
#define LOG_ROWS 12

static uint8_t level[NKNOWN];
static uint16_t count[NKNOWN];
static char logbuf[LOG_ROWS][20];
static uint32_t log_n;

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
    GPIO_BSRR(p->base) = 1u << p->pin; /* ODR=1 -> Pull-up */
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

static void log_push(const char *text) {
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
    for (uint32_t k = 0; k < 15 && text[k]; k++) {
        l[5 + k] = text[k];
    }
}

static void draw_log(void) {
    for (uint32_t r = 0; r < LOG_ROWS; r++) {
        put_str(20, 2 + r, "                    ", WHITE, BLACK);
        put_str(20, 2 + r, logbuf[r], CYAN, BLACK);
    }
}

static void draw_row(uint32_t i) {
    char line[16];
    for (uint32_t k = 0; k < 16; k++) {
        line[k] = 0;
    }
    for (uint32_t k = 0; k < 7; k++) {
        line[k] = ' ';
    }
    copy_name(line, known[i].label);
    line[8] = level[i] ? '1' : '0';
    line[9] = ' ';
    line[10] = 'n';
    line[11] = '=';
    fmt_dec(&line[12], count[i] % 1000, 3);
    put_str(0, 2 + i, line, level[i] ? WHITE : YELLOW, BLACK);
}

/* Ein Durchlauf: jeder Pin kurz als Ausgang Low, alle anderen als Pull-up-Eingang lesen.
 * conn[i] Bit j = 1: Pin j liest Low, waehrend Pin i Low getrieben wird (Verbindung i->j). */
static void scan_matrix(uint16_t *conn) {
    for (uint32_t i = 0; i < NSC; i++) {
        GPIO_BRR(sc[i].base) = 1u << sc[i].pin;
        cfg_mode(&sc[i], 0x2u);
        for (volatile int w = 0; w < 40; w++) {
            __asm__ volatile("nop");
        }
        uint16_t c = 0;
        for (uint32_t j = 0; j < NSC; j++) {
            if (j != i && !read_pin(&sc[j])) {
                c |= (uint16_t)(1u << j);
            }
        }
        conn[i] = c;
        cfg_in_pullup(&sc[i]);
    }
}

int main(void) {
    RCC_APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_IOPBEN | RCC_APB2ENR_IOPCEN | RCC_APB2ENR_IOPDEN |
                   RCC_APB2ENR_AFIOEN;
    AFIO_MAPR = (AFIO_MAPR & ~(7u << 24)) | (2u << 24); /* JTAG aus, SWD an: gibt PA15, PB3, PB4 frei */

    GPIO_BRR(GPIOA_BASE) = 1u << 15; /* Backlight an (active-low) */
    GPIO_CRH(GPIOA_BASE) = (GPIO_CRH(GPIOA_BASE) & ~(0xFu << 28)) | (0x2u << 28);

    GPIO_CRL(GPIOB_BASE) = (GPIO_CRL(GPIOB_BASE) & ~0xFFFFFFFFu) | 0x33333333u;
    GPIO_CRH(GPIOB_BASE) = (GPIO_CRH(GPIOB_BASE) & ~0xFFu) | 0x33u;
    GPIO_CRH(GPIOC_BASE) = (GPIO_CRH(GPIOC_BASE) & ~(0xFFFu << 20)) | (0x222u << 20);

    for (uint32_t i = 0; i < NKNOWN; i++) {
        cfg_in_pullup(&known[i].p);
    }
    for (uint32_t i = 0; i < NSC; i++) {
        cfg_in_pullup(&sc[i]);
    }

    lcd_init();
    set_window(0, 0, 320, 240);
    for (uint32_t i = 0; i < 320u * 240u; i++) {
        data(0);
        data(0);
    }
    put_str(0, 0, "GE150 EINGABETEST v0.8", GREEN, BLACK);
    put_str(0, 1, "Bekannte | Log (Durchgang)", WHITE, BLACK);
    put_str(0, 11, "Matrix-Suche aktiv:", WHITE, BLACK);
    put_str(0, 12, "Taster unter LEDs,", WHITE, BLACK);
    put_str(0, 13, "IR-Sensor testen.", WHITE, BLACK);
    delay_ms(300);

    uint16_t base[16], cur[16], prev[16];
    uint8_t stable[16];
    scan_matrix(base);
    for (uint32_t i = 0; i < NSC; i++) {
        prev[i] = base[i];
        stable[i] = 0;
    }
    for (uint32_t i = 0; i < NKNOWN; i++) {
        level[i] = (uint8_t)read_pin(&known[i].p);
        draw_row(i);
    }

    while (1) {
        g_heartbeat++;
        int changed = 0;

        for (uint32_t i = 0; i < NKNOWN; i++) {
            uint32_t v = read_pin(&known[i].p);
            if (v != level[i]) {
                delay_ms(2);
                v = read_pin(&known[i].p);
                if (v != level[i]) {
                    level[i] = (uint8_t)v;
                    count[i]++;
                    char t[16];
                    for (uint32_t k = 0; k < 16; k++) {
                        t[k] = 0;
                    }
                    copy_name(t, known[i].label);
                    t[8] = v ? 'H' : 'L';
                    log_push(t);
                    draw_row(i);
                    changed = 1;
                }
            }
        }

        scan_matrix(cur);
        for (uint32_t i = 0; i < NSC; i++) {
            if (cur[i] == prev[i]) {
                if (stable[i] < 255) {
                    stable[i]++;
                }
            } else {
                stable[i] = 0;
                prev[i] = cur[i];
            }
            if (stable[i] == 3 && cur[i] != base[i]) {
                uint16_t d = cur[i] ^ base[i];
                for (uint32_t j = 0; j < NSC; j++) {
                    if (d & (1u << j)) {
                        char t[16];
                        for (uint32_t k = 0; k < 16; k++) {
                            t[k] = 0;
                        }
                        copy_name(t, sc[i].name);
                        uint32_t k = 0;
                        while (t[k]) {
                            k++;
                        }
                        t[k++] = '>';
                        copy_name(&t[k], sc[j].name);
                        while (t[k]) {
                            k++;
                        }
                        t[k++] = ' ';
                        t[k] = (cur[i] & (1u << j)) ? '1' : '0';
                        log_push(t);
                        changed = 1;
                    }
                }
                base[i] = cur[i];
            }
        }
        if (changed) {
            draw_log();
        }
    }
}
