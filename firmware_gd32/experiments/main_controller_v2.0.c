/* OpenGE150 GD32 v2.0: Controller fuer den unveraenderten Original-RT1052 (Mooer-Protokoll ueber USART1).
 * Bedienung: Enc oben = AMP-Typ, Enc unten = Wert des gewaehlten AMP-Parameters, Taster unten = naechster
 * Parameter, Taster oben = AMP an/aus, TAP/RHYTHM = CAB-Typ +/-, Fusstaster links = DS an/aus, rechts = REV
 * an/aus, Master-Poti = FB 82. Display wie v0.6 (Backlight PA15 active-low, ST7789 Bitbang). */
#include "font8x16.h"
#include "names.h"
#include "boot_frames.h"
#include "gd32f103.h"

volatile uint32_t g_heartbeat;

/* ---- SysTick: Millisekunden (Takt 72 MHz nach clock_init) ---- */
#define SYST_CSR REG32(0xE000E010u)
#define SYST_RVR REG32(0xE000E014u)
#define SYST_CVR REG32(0xE000E018u)
#define FLASH_ACR REG32(0x40022000u)
static volatile uint32_t g_ms;
void SysTick_Handler(void) {
    g_ms++;
}

static void delay_ms(uint32_t ms) {
    uint32_t t = g_ms;
    while (g_ms - t < ms) {
    }
}

/* Takt deterministisch setzen, egal was der Bootloader hinterlaesst: erst auf HSI, PLL aus, dann
 * HSE 8 MHz -> PLL x9 = 72 MHz, APB1 /2, ADC /6, USB /1,5 (48 MHz), Flash 2 Waitstates + Prefetch. */
static void clock_init(void) {
    RCC_CR |= 1u;                      /* HSION */
    while (!(RCC_CR & 2u)) {
    }
    RCC_CFGR &= ~3u;                   /* SW = HSI */
    while (RCC_CFGR & 0xCu) {
    }
    RCC_CR &= ~(1u << 24);             /* PLL aus */
    RCC_CR |= 1u << 16;                /* HSEON */
    for (uint32_t i = 0; i < 200000 && !(RCC_CR & (1u << 17)); i++) {
    }
    if (!(RCC_CR & (1u << 17))) {
        return;                        /* HSE faellt aus: auf HSI weiterlaufen */
    }
    FLASH_ACR = 0x12u;                 /* PRFTBE | LATENCY = 2 */
    RCC_CFGR = (4u << 8) | (2u << 14) | (1u << 16) | (7u << 18); /* PPRE1 /2, ADCPRE /6, PLLSRC HSE, x9 */
    RCC_CR |= 1u << 24;
    while (!(RCC_CR & (1u << 25))) {
    }
    RCC_CFGR |= 2u;                    /* SW = PLL */
    while ((RCC_CFGR & 0xCu) != 0x8u) {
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
} Pin;

static void cfg_mode(const Pin *p, uint32_t mode) {
    uint32_t sh = (p->pin & 7u) * 4u;
    if (p->pin < 8) {
        GPIO_CRL(p->base) = (GPIO_CRL(p->base) & ~(0xFu << sh)) | (mode << sh);
    } else {
        GPIO_CRH(p->base) = (GPIO_CRH(p->base) & ~(0xFu << sh)) | (mode << sh);
    }
}

static void cfg_in_pullup(uint32_t base, uint32_t pin) {
    Pin p = {base, (uint8_t)pin};
    cfg_mode(&p, 0x8u);
    GPIO_BSRR(base) = 1u << pin;
}

static void cfg_out(uint32_t base, uint32_t pin) {
    Pin p = {base, (uint8_t)pin};
    cfg_mode(&p, 0x3u);
}

static inline uint32_t rd(uint32_t base, uint32_t pin) {
    return (GPIO_IDR(base) >> pin) & 1u;
}

/* ---- USART1 (PA9 TX, PA10 RX), 115200 8N1 @ HSI 8 MHz ---- */
#define RXBUF 512u
static volatile uint8_t rxbuf[RXBUF];
static volatile uint32_t rxw, rxr;

void USART1_IRQHandler(void) {
    uint32_t sr = USART1_SR;
    if (sr & ((1u << 5) | (1u << 3))) {
        uint8_t b = (uint8_t)USART1_DR;
        rxbuf[rxw++ & (RXBUF - 1)] = b;
    }
}

static void uart_init(void) {
    RCC_APB2ENR |= (1u << 14);
    GPIO_CRH(GPIOA_BASE) = (GPIO_CRH(GPIOA_BASE) & ~(0xFFu << 4)) | (0x8Bu << 4); /* PA9 AF-PP 50 MHz, PA10 Pull-up-Eingang */
    GPIO_BSRR(GPIOA_BASE) = 1u << 10;
    USART1_BRR = 0x271; /* 72 MHz / 115200 = 625 */
    USART1_CR1 = (1u << 13) | (1u << 5) | (1u << 3) | (1u << 2);
    NVIC_ISER1 = 1u << (37 - 32);
}

static void uart_tx(uint8_t b) {
    while (!(USART1_SR & (1u << 7))) {
    }
    USART1_DR = b;
}

static uint32_t tx_frames;

static void send_frame(uint8_t blk, uint8_t par, uint32_t val) {
    uart_tx(blk);
    uart_tx(par);
    uart_tx((uint8_t)((val >> 14) & 3u));
    uart_tx((uint8_t)((val >> 7) & 0x7Fu));
    uart_tx((uint8_t)(val & 0x7Fu));
    tx_frames++;
}

/* ---- Preset ---- */
enum { B_FX, B_DS, B_AMP, B_CAB, B_NS, B_EQ, B_MOD, B_DLY, B_REV, NB };
static const uint8_t blk_code[NB] = {0xF0, 0xF1, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8, 0xF9};
static const char *const *const blk_names[NB] = {names_FX, names_DS, names_AMP, names_CAB, names_NS,
                                                names_EQ, names_MOD, names_DLY, names_REV};
static const char *const blk_label[NB] = {"FX ", "DS ", "AMP", "CAB", "NS ", "EQ ", "MOD", "DLY", "REV"};

typedef struct {
    uint8_t on;
    uint8_t type;
    uint16_t p[9];
} Blk;
/* Werte der Original-Startsequenz (docs/GD32_BOOT_SEQUENCE.md), damit UI-Zustand und RT zusammenpassen */
static Blk blk[NB] = {
    [B_FX] = {1, 6, {100, 100, 43, 100}},
    [B_DS] = {0, 0, {50, 50, 50}},
    [B_AMP] = {1, 0, {95, 85, 12, 64, 62, 65}},
    [B_CAB] = {1, 0, {4, 4, 8, 31}},
    [B_NS] = {0, 0, {50, 50, 50}},
    [B_EQ] = {0, 0, {16, 16, 16, 16, 16, 16, 100, 600, 1250}},
    [B_MOD] = {0, 0, {50, 0, 55, 50, 275, 120}},
    [B_DLY] = {0, 0, {0}},
    [B_REV] = {1, 0, {3, 19, 20, 90}},
};

static void send_type(uint32_t i) {
    send_frame(blk_code[i], 0x81, blk[i].on ? (uint32_t)blk[i].type + 1u : 0u);
}

static void send_par(uint32_t i, uint32_t j) {
    send_frame(blk_code[i], (uint8_t)(0x82 + j), blk[i].p[j]);
}

static void send_all(void) {
    delay_ms(1000); /* Original: HAL_Delay(1000) nach dem Handshake */
    delay_ms(5);
    for (uint32_t i = 0; i < N_BOOT_FRAMES; i++) {
        for (uint32_t k = 0; k < 5; k++) {
            uart_tx(boot_frames[i][k]);
        }
        tx_frames++;
        delay_ms(2);
    }
    /* Original: FB 80 = Master-Pegel aus dem Pedal-IR-Sensor (12 Bit, Index = Wert>>5); die Boot-Sequenz
     * endet mit 0 = stumm, bis das Pedal einen Wert liefert. Ohne Pedal: volle Lautstaerke. */
    send_frame(0xFB, 0x80, 4095);
}

/* ---- LEDs ---- */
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

static void leds_update(void) {
    uint8_t b = 0;
    for (uint32_t i = 0; i < 8; i++) {
        if (blk[i].on) {
            b |= (uint8_t)(1u << (7 - i));
        }
    }
    sr_send(b);
    if (blk[B_REV].on) {
        GPIO_BSRR(GPIOA_BASE) = 1u << 5;
    } else {
        GPIO_BRR(GPIOA_BASE) = 1u << 5;
    }
}

/* ---- ADC (Master-Poti PC2 = ch12) ---- */
#define ADC1_BASE 0x40012400u
#define ADC_SR    REG32(ADC1_BASE + 0x00)
#define ADC_CR2   REG32(ADC1_BASE + 0x08)
#define ADC_SMPR1 REG32(ADC1_BASE + 0x0C)
#define ADC_SMPR2 REG32(ADC1_BASE + 0x10)
#define ADC_SQR1  REG32(ADC1_BASE + 0x2C)
#define ADC_SQR3  REG32(ADC1_BASE + 0x34)
#define ADC_DR    REG32(ADC1_BASE + 0x4C)

static void adc_init(void) {
    RCC_APB2ENR |= (1u << 9);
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

/* ---- Text-Helfer ---- */
static char *ap(char *o, const char *s) {
    while (*s) {
        *o++ = *s++;
    }
    return o;
}
static char *apn(char *o, uint32_t v, uint32_t d) {
    fmt_dec(o, v, d);
    return o + d;
}
static char *aph(char *o, uint32_t v, uint32_t d) {
    fmt_hex(o, v, d);
    return o + d;
}
static void line(uint32_t row, const char *s, uint16_t fg) {
    char b[41];
    uint32_t n = 0;
    while (s[n] && n < 40) {
        b[n] = s[n];
        n++;
    }
    while (n < 40) {
        b[n++] = ' ';
    }
    b[40] = 0;
    put_str(0, row, b, fg, BLACK);
}

static uint32_t sel_par;
static uint32_t master_val = 100;
static uint32_t rt_ok;
static uint32_t hs_tries;
static uint8_t last_frames[4][4];
static uint32_t nframes;

static void draw_blk(uint32_t i, uint32_t row) {
    char b[41], *o = b;
    o = ap(o, blk_label[i]);
    o = ap(o, blk[i].on ? " ON  " : " OFF ");
    o = apn(o, blk[i].type, 2);
    *o++ = ' ';
    o = ap(o, blk_names[i][blk[i].type]);
    *o = 0;
    line(row, b, blk[i].on ? WHITE : 0x7BEFu);
}

static void draw_amp_params(void) {
    for (uint32_t r = 0; r < 2; r++) {
        char b[41], *o = b;
        for (uint32_t c = 0; c < 3; c++) {
            uint32_t j = r * 3 + c;
            *o++ = (j == sel_par) ? '>' : ' ';
            *o++ = 'P';
            *o++ = (char)('1' + j);
            *o++ = ' ';
            o = apn(o, blk[B_AMP].p[j], 3);
            *o++ = ' ';
            *o++ = ' ';
        }
        *o = 0;
        line(3 + r, b, YELLOW);
    }
}

static void draw_status(void) {
    char b[41], *o = b;
    o = ap(o, "RT: ");
    if (rt_ok) {
        o = ap(o, "OK  ");
    } else {
        o = ap(o, "wait ");
        o = apn(o, hs_tries, 2);
    }
    o = ap(o, "  TX ");
    o = apn(o, tx_frames % 10000, 4);
    o = ap(o, "  MASTER ");
    o = apn(o, master_val, 3);
    *o = 0;
    line(1, b, rt_ok ? GREEN : YELLOW);
}

static void draw_rx(void) {
    line(9, "RX (RT1052 -> GD32):", CYAN);
    for (uint32_t k = 0; k < 4; k++) {
        char b[41], *o = b;
        for (uint32_t i = 0; i < 4; i++) {
            o = aph(o, last_frames[k][i], 2);
            *o++ = ' ';
        }
        *o = 0;
        line(10 + k, b, WHITE);
    }
}

static void draw_all(void) {
    line(0, "OpenGE150 GD32 v2.0", GREEN);
    draw_status();
    draw_blk(B_AMP, 2);
    draw_amp_params();
    draw_blk(B_CAB, 5);
    draw_blk(B_DS, 6);
    draw_blk(B_REV, 7);
    line(8, "", WHITE);
    draw_rx();
}

static void rx_poll(void) {
    static uint8_t win[4];
    static uint32_t fi;
    int got = 0;
    while (rxr != rxw) {
        uint8_t b = rxbuf[rxr++ & (RXBUF - 1)];
        win[0] = win[1];
        win[1] = win[2];
        win[2] = win[3];
        win[3] = b;
        last_frames[nframes & 3u][fi] = b;
        fi++;
        if (fi == 4) {
            fi = 0;
            nframes++;
            got = 1;
        }
        if (win[0] == 0xAA && win[1] == 0xAA && win[2] == 0 && win[3] == 0) {
            rt_ok = 0; /* triggert (erneutes) Laden */
            hs_tries = 0xFFFFu;
        }
    }
    if (got) {
        draw_rx();
    }
}

static const uint8_t mat_row_pin[2] = {7, 5};

int main(void) {
    clock_init();
    SYST_RVR = 72000 - 1;
    SYST_CVR = 0;
    SYST_CSR = 7; /* Prozessortakt, IRQ an, enable */

    RCC_APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_IOPBEN | RCC_APB2ENR_IOPCEN | RCC_APB2ENR_IOPDEN |
                   RCC_APB2ENR_AFIOEN;
    AFIO_MAPR = (AFIO_MAPR & ~(7u << 24)) | (4u << 24); /* SWD aus: PA13/PA14 sind LEDs */

    GPIO_BRR(GPIOA_BASE) = 1u << 15;
    GPIO_CRH(GPIOA_BASE) = (GPIO_CRH(GPIOA_BASE) & ~(0xFu << 28)) | (0x2u << 28);
    GPIO_CRL(GPIOB_BASE) = 0x33333333u;
    GPIO_CRH(GPIOB_BASE) = (GPIO_CRH(GPIOB_BASE) & ~0xFFu) | 0x33u;
    GPIO_CRH(GPIOC_BASE) = (GPIO_CRH(GPIOC_BASE) & ~(0xFFFu << 20)) | (0x222u << 20);

    cfg_out(GPIOB_BASE, 13);
    cfg_out(GPIOB_BASE, 15);
    GPIO_BRR(GPIOB_BASE) = (1u << 13) | (1u << 15);
    GPIO_BSRR(GPIOA_BASE) = (1u << 2) | (1u << 3) | (1u << 7);
    cfg_out(GPIOA_BASE, 2);
    cfg_out(GPIOA_BASE, 3);
    static const uint8_t direct[5] = {4, 5, 6, 13, 14};
    for (uint32_t k = 0; k < 5; k++) {
        GPIO_BRR(GPIOA_BASE) = 1u << direct[k];
        cfg_out(GPIOA_BASE, direct[k]);
    }
    cfg_out(GPIOA_BASE, 7);
    GPIO_BSRR(GPIOC_BASE) = 1u << 5;
    cfg_out(GPIOC_BASE, 5);
    cfg_in_pullup(GPIOD_BASE, 2);
    cfg_in_pullup(GPIOC_BASE, 4);
    cfg_in_pullup(GPIOC_BASE, 12);
    cfg_in_pullup(GPIOA_BASE, 0);
    cfg_in_pullup(GPIOA_BASE, 1);
    cfg_in_pullup(GPIOC_BASE, 3);
    cfg_in_pullup(GPIOC_BASE, 6);
    cfg_in_pullup(GPIOC_BASE, 7);
    cfg_in_pullup(GPIOC_BASE, 8);
    cfg_in_pullup(GPIOA_BASE, 8);
    cfg_in_pullup(GPIOB_BASE, 11);
    {
        Pin p = {GPIOC_BASE, 2};
        cfg_mode(&p, 0x0u); /* PC2 analog */
    }

    lcd_init();
    set_window(0, 0, 320, 240);
    for (uint32_t i = 0; i < 320u * 240u; i++) {
        data(0);
        data(0);
    }
    adc_init();
    uart_init();
    leds_update();
    draw_all();

    uint32_t last_hs = 0, last_adc = 0;
    uint8_t ea = 1, eb_u = 1, ua = 1, bo = 1, bu = 1, fl = 1, fr = 1, mrow[6] = {1, 1, 1, 1, 1, 1};
    (void)eb_u;

    while (1) {
        g_heartbeat++;
        rx_poll();

        /* Handshake */
        if (!rt_ok) {
            if (hs_tries == 0xFFFFu) {
                delay_ms(20);
                send_all();
                rt_ok = 1;
                hs_tries = 0;
                draw_status();
            } else if (g_ms - last_hs >= 100) {
                last_hs = g_ms;
                hs_tries = hs_tries >= 99 ? 1 : hs_tries + 1;
                send_frame(0xFB, 0x86, 1);
                draw_status();
            }
        }

        /* Encoder oben: AMP-Typ */
        uint8_t a = (uint8_t)rd(GPIOA_BASE, 0);
        if (a != ea) {
            ea = a;
            if (!a) {
                uint32_t t = blk[B_AMP].type;
                t = rd(GPIOA_BASE, 1) ? (t + 1) % N_AMP : (t + N_AMP - 1) % N_AMP;
                blk[B_AMP].type = (uint8_t)t;
                send_type(B_AMP);
                draw_blk(B_AMP, 2);
            }
        }
        /* Encoder unten: Wert des gewaehlten Parameters */
        uint8_t u = (uint8_t)rd(GPIOC_BASE, 7);
        if (u != ua) {
            ua = u;
            if (!u) {
                int v = (int)blk[B_AMP].p[sel_par];
                v += rd(GPIOC_BASE, 8) ? 1 : -1;
                if (v < 0) {
                    v = 0;
                }
                if (v > 100) {
                    v = 100;
                }
                blk[B_AMP].p[sel_par] = (uint16_t)v;
                send_par(B_AMP, sel_par);
                draw_amp_params();
            }
        }
        /* Encoder-Taster */
        uint8_t t1 = (uint8_t)rd(GPIOC_BASE, 3);
        if (t1 != bo) {
            bo = t1;
            if (!t1) {
                blk[B_AMP].on ^= 1u;
                send_type(B_AMP);
                draw_blk(B_AMP, 2);
                leds_update();
            }
        }
        uint8_t t2 = (uint8_t)rd(GPIOC_BASE, 6);
        if (t2 != bu) {
            bu = t2;
            if (!t2) {
                sel_par = (sel_par + 1) % 6;
                draw_amp_params();
            }
        }
        /* Fusstaster: DS / REV */
        uint8_t f1 = (uint8_t)rd(GPIOA_BASE, 8);
        if (f1 != fl) {
            fl = f1;
            if (!f1) {
                blk[B_DS].on ^= 1u;
                send_type(B_DS);
                draw_blk(B_DS, 6);
                leds_update();
            }
        }
        uint8_t f2 = (uint8_t)rd(GPIOB_BASE, 11);
        if (f2 != fr) {
            fr = f2;
            if (!f2) {
                blk[B_REV].on ^= 1u;
                send_type(B_REV);
                draw_blk(B_REV, 7);
                leds_update();
            }
        }

        /* Matrix: nur TAP (M2) und RHYTHM (M1) auswerten */
        uint8_t now[6];
        GPIO_BRR(GPIOA_BASE) = 1u << mat_row_pin[0];
        delay_ms(2);
        now[0] = (uint8_t)rd(GPIOD_BASE, 2);
        now[1] = (uint8_t)rd(GPIOC_BASE, 4);
        now[2] = (uint8_t)rd(GPIOC_BASE, 12);
        GPIO_BSRR(GPIOA_BASE) = 1u << mat_row_pin[0];
        GPIO_BRR(GPIOC_BASE) = 1u << mat_row_pin[1];
        delay_ms(2);
        now[3] = (uint8_t)rd(GPIOD_BASE, 2);
        now[4] = (uint8_t)rd(GPIOC_BASE, 4);
        now[5] = (uint8_t)rd(GPIOC_BASE, 12);
        GPIO_BSRR(GPIOC_BASE) = 1u << mat_row_pin[1];
        for (uint32_t i = 0; i < 6; i++) {
            if (now[i] != mrow[i]) {
                mrow[i] = now[i];
                if (!now[i] && (i == 1 || i == 2)) {
                    uint32_t t = blk[B_CAB].type;
                    t = (i == 2) ? (t + 1) % N_CAB : (t + N_CAB - 1) % N_CAB;
                    blk[B_CAB].type = (uint8_t)t;
                    send_type(B_CAB);
                    draw_blk(B_CAB, 5);
                }
            }
        }

        /* Master-Poti */
        if (rt_ok && g_ms - last_adc >= 40) {
            last_adc = g_ms;
            uint32_t v = adc_read(12) * 100u / 4095u;
            uint32_t d = v > master_val ? v - master_val : master_val - v;
            if (d >= 2) {
                master_val = v;
                send_frame(0xFB, 0x82, v);
                draw_status();
            }
        }
    }
}
