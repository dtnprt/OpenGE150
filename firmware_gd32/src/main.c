/* OpenGE150 GD32 v0.x: UI + USB-MIDI-Bruecke zum RT1052 (Mooer-Protokoll ueber USART1).
 * Bedienung: Enc oben = Modell, Enc unten = Wert des gewaehlten Parameters (Gain..Master, Gate Thr/Rel/Dpt),
 * Taster unten = naechster Parameter, Taster oben = NAM an/aus, TAP/RHYTHM = Cab-IR, Fusstaster links =
 * Noise Gate an/aus, rechts = Cab an/aus, EXP = Pedal als Volume-Pedal an/aus, SYSTEM = Pedal-Kalibrierung
 * zuruecksetzen, Master-Poti = FB 82. Pegelanzeige In/Out kommt vom RT (Rahmen E5). Display: ST7789 Bitbang. */
#include "font8x16.h"
#include "boot_frames.h"
#include "gd32f103.h"
#include "usb.h"

volatile uint32_t g_heartbeat;

/* ---- SysTick: Millisekunden (Takt 72 MHz nach clock_init) ---- */
#define SYST_CSR REG32(0xE000E010u)
#define SYST_RVR REG32(0xE000E014u)
#define SYST_CVR REG32(0xE000E018u)
#define FLASH_ACR REG32(0x40022000u)
static volatile uint32_t g_ms;
static void enc_poll(void);
void SysTick_Handler(void) {
    g_ms++;
    enc_poll();                         /* Encoder im 1-kHz-Takt abtasten, unabhaengig von der (langsamen) Hauptschleife */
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

#define WHITE  0xFFDEu /* Monokai #F8F8F2 */
#define BLACK  0x2144u /* Monokai #272822 */
#define YELLOW WHITE   /* nur Gruen als Akzent: ehemals gelb -> weiss */
#define GREEN  0xA705u /* Monokai #A6E22E */
#define CYAN   GREEN
#define RED    0xF92Eu /* Monokai #F92672 */
#define GREY   0x738Bu /* Monokai #75715E */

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

/* Quadratur-Decoder fuer beide Encoder (oben PA0/PA1, unten PC7/PC8). Ungueltige Uebergaenge zaehlen nicht (Prellen).
 * Vier Viertelschritte = eine Raste. Positiv = "hoch/naechster" (entspricht der bisherigen Richtung). */
static volatile int32_t enc_u, enc_l;
static void enc_poll(void) {
    static const int8_t q[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
    static uint8_t su = 3, sl = 3;
    const uint8_t nu = (uint8_t)((rd(GPIOA_BASE, 0) << 1) | rd(GPIOA_BASE, 1));
    const uint8_t nl = (uint8_t)((rd(GPIOC_BASE, 7) << 1) | rd(GPIOC_BASE, 8));
    enc_u -= q[(su << 2) | nu]; su = nu;
    enc_l -= q[(sl << 2) | nl]; sl = nl;
}
/* ganze Rasten abholen (Rest bleibt stehen) */
static int32_t enc_take(volatile int32_t *acc) {
    __asm__ volatile("cpsid i");
    const int32_t a = *acc, st = a / 4;
    *acc = a - st * 4;
    __asm__ volatile("cpsie i");
    return st;
}

/* ---- USART1 (PA9 TX, PA10 RX), 115200 8N1 @ HSI 8 MHz ---- */
#define RXBUF 512u
static volatile uint8_t rxbuf[RXBUF];
static volatile uint32_t rxw, rxr;

static volatile uint32_t rx_bytes, rx_ore, rx_fe, rx_ne;   /* Diagnose: empfangene Bytes, Ueberlauf-/Rahmen-/Rauschfehler */
static uint32_t rx_e5, rx_rehs;                          /* Pegelrahmen, automatische neue Handshakes */

void USART1_IRQHandler(void) {
    uint32_t sr = USART1_SR;
    if (sr & ((1u << 5) | (1u << 3) | (1u << 2) | (1u << 1))) {      /* RXNE, ORE, NE, FE: DR lesen loescht die Flags */
        uint8_t b = (uint8_t)USART1_DR;
        if (sr & (1u << 3)) rx_ore++;
        if (sr & (1u << 2)) rx_ne++;
        if (sr & (1u << 1)) rx_fe++;
        if (sr & ((1u << 5) | (1u << 3))) {
            rxbuf[rxw++ & (RXBUF - 1)] = b;
            rx_bytes++;
        }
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
/* Namen der Modelle/IRs aus dem Profilpaket im RT (Befehl 02 NAME), Zaehler aus INFO */
#define MAX_PROF 16
static char nm_amp[MAX_PROF][24], nm_cab[MAX_PROF][24];
static uint32_t n_amp, n_cab;
static uint32_t names_dirty = 1;

typedef struct {
    uint8_t on;
    uint8_t type;
    uint16_t p[9];
} Blk;
/* Werte der Original-Startsequenz (docs/GD32_BOOT_SEQUENCE.md), damit UI-Zustand und RT zusammenpassen */
static Blk blk[NB] = {
    [B_FX] = {1, 6, {100, 100, 43, 100}},
    [B_DS] = {0, 0, {50, 50, 50}},
    [B_AMP] = {1, 0, {50, 50, 50, 50, 50, 80}},   /* Gain Bass Mid Treble Presence Master */
    [B_CAB] = {1, 0, {4, 4, 8, 31}},
    [B_NS] = {0, 0, {40, 35, 60}},           /* Gate: Schwelle -56 dBFS, Release ~190 ms, Tiefe ~52 dB */
    [B_EQ] = {1, 0, {16, 16, 16, 16, 16, 16, 100, 600, 1250}},   /* EQ-Schalter: Bass/Mid/Treble/Presence an */
    [B_MOD] = {0, 0, {50, 0, 55, 50, 275, 120}},
    [B_DLY] = {0, 0, {0}},
    [B_REV] = {0, 0, {3, 19, 20, 90}},
};

static void send_type(uint32_t i) {
    send_frame(blk_code[i], 0x81, blk[i].on ? (uint32_t)blk[i].type + 1u : 0u);
}

static uint32_t ped_tgt;             /* je Preset: 0 = Pedal regelt den Ausgang, 1 = den Eingang */
static uint32_t cab_r;              /* je Preset: 0 = rechte IR wie links, sonst Index+1 der rechten IR */
static void send_cab_r(void);
static void send_par(uint32_t i, uint32_t j) {
    send_frame(blk_code[i], (uint8_t)(0x82 + j), blk[i].p[j]);
}
#define IN_TRIM_MAX 20
static int32_t in_trim;               /* globaler Eingangspegel -20..+20 dB (Einstellung, nicht im Preset) */
static void send_in_trim(void) { send_frame(0xFB, 0x89, (uint32_t)(in_trim + IN_TRIM_MAX)); }
static void send_cab_r(void) { send_frame(blk_code[B_CAB], 0x8B, cab_r); }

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
    /* AMP/CAB auf den UI-Zustand setzen (die Original-Sequenz hat eigene Werte geschickt) */
    send_type(B_AMP); delay_ms(2);
    for (uint32_t j = 0; j < 6; j++) { send_par(B_AMP, j); delay_ms(2); }
    send_type(B_CAB); delay_ms(2);
    send_type(B_NS); delay_ms(2);
    send_type(B_EQ); delay_ms(2);
    send_frame(0xFB, 0x87, ped_tgt); delay_ms(2);
    send_cab_r(); delay_ms(2);
    send_in_trim(); delay_ms(2);
    for (uint32_t j = 0; j < 3; j++) { send_par(B_NS, j); delay_ms(2); }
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

static uint32_t adc_once(void) {
    ADC_CR2 |= (1u << 22);
    while (!(ADC_SR & (1u << 1))) {
    }
    return ADC_DR & 0xFFFu;
}
/* Kanal wechseln, erste Wandlung verwerfen (Restladung des vorigen Kanals), dann vier mitteln */
static uint32_t adc_read(uint32_t ch) {
    ADC_SQR3 = ch;
    (void)adc_once();
    uint32_t sum = 0;
    for (uint32_t i = 0; i < 4; i++) sum += adc_once();
    return sum / 4u;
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
static __attribute__((unused)) char *aph(char *o, uint32_t v, uint32_t d) {
    fmt_hex(o, v, d);
    return o + d;
}
static char *apl(char *o, uint32_t v) {                            /* Dezimal ohne fuehrende Nullen (mind. 1 Ziffer) */
    char t[10]; uint32_t n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v && n < sizeof t);
    while (n) *o++ = t[--n];
    return o;
}
static uint32_t master_val = 100;
static uint32_t rt_ok;
static uint32_t hs_tries;
static uint32_t mat_busy_until, master_raw;   /* Poti/Pedal einfrieren, solange eine Matrix-Taste gedrueckt ist */
static uint32_t ped_mode;            /* je Preset (rsv[0] Bit 2): Pedal an */
static uint32_t ped_min = 4095, ped_max, ped_val = 4095, ped_raw;     /* Kalibrierung min/max ist global und wird gespeichert */
static uint32_t ped_cal_ms, ped_edit;                                 /* Zeitpunkt der letzten ungespeicherten Kalibrieraenderung; Pedal im Menue geaendert */
static uint8_t m_in, m_out, m_fl, m_load = 255;
static uint8_t rt_vmaj, rt_vmin, rt_ver_ok;                            /* RT-Firmware-Version (Rahmen E8) */    /* Pegel vom RT: 0..127 = -60..0 dBFS; flags 1 Gate offen, 2 Clip, 4 Modell, 8 Paket */
static uint32_t m_ms;                /* Zeitpunkt des letzten Pegelrahmens */


#define N_PRESETS 32
typedef struct { char name[16]; uint8_t amp_on, model, cab_on, ir, ns_on, a[6], g[3], rsv[2]; } Preset;
typedef struct { uint32_t magic, seq, crc; uint8_t cur, midi_ch, flags; int8_t in_trim; } PStoreHdr;   /* in_trim: dB, vor v0.24 immer 0 */
typedef struct { uint32_t magic; uint16_t min, max; uint32_t crc; } PCal;   /* hinter den Presets; fehlt in Staenden vor v0.23 */
_Static_assert(sizeof(Preset) == 32, "Preset is 32 bytes");
_Static_assert(sizeof(PStoreHdr) == 16, "Header is 16 bytes");

static Preset presets[N_PRESETS];
static uint32_t cur_preset, preset_dirty, midi_ch;
#define FW_VMAJOR 0u                  /* GD32-Firmware-Version: einzige Stelle (Splash, Menue, Ping, SysEx) */
#define FW_VMINOR 24u
#define SF_NO_SEND 1u                 /* set_flags: Bit gesetzt = Funktion AUS (Standard 0 = alles an) */
#define SF_NO_RECV 2u
#define SF_NO_CC   4u
#define SF_NO_CAB  8u                 /* Cab-Simulation global aus (gilt fuer alle Presets) */
#define SF_BIG     16u                /* grosser Anzeigemodus: nur Presetnummer + Name */
static uint32_t set_flags, set_changed;
static uint32_t edit_until;                                         /* != 0: Edit-Ansicht kurzzeitig statt Grossanzeige (bis g_ms == edit_until) */
#define BIG_ON() ((set_flags & SF_BIG) && !edit_until)
#define EDIT_MS 4000u
static void cab_sync(void) {                                       /* blk[B_CAB].on ist global: in die Einstellungen uebernehmen */
    if (blk[B_CAB].on) set_flags &= ~SF_NO_CAB; else set_flags |= SF_NO_CAB;
    set_changed = 1;
}
static uint32_t store_base, store_seq;

/* ---- Oberflaeche (320x240), Aufbau wie das NAM-Gateway-Plugin ----
 * Titel: Presetnummer + -name. Links/rechts senkrechte Pegelbalken (IN/OUT). Eine Reihe mit sechs Reglern
 * (Gain, Gate-Schwelle, Bass, Mid, Treble, Master) mit Wert darunter, Gate-Schalter unter der Schwelle.
 * Unten Leisten fuer Modell (NAM) und Cab-IR mit Ein/Aus-Schalter, darunter eine Statuszeile.
 * Auswahl (unterer Encoder) = cyanfarbener Rahmen. SYSTEM-Taste = Debug-Ansicht (Textzeilen). */
#define C_PANEL 0x39E6u /* Monokai #3E3D32 */
#define C_OFF   0x4A47u /* Monokai #49483E */
#define C_ORG   GREEN
#define C_BLUE  GREEN
#define C_AMBER GREEN
#define C_LIME  GREEN

#define N_VP 9                       /* 0 Modell, 1 Cab-IR, 2..6 Regler (Gain, Gate, Bass, Mid, Treb); Output = Vol-Poti, nur Anzeige */
static uint32_t sel_par;
static uint32_t dbg;                 /* 1 = Debug-Ansicht */
static uint32_t stm, stm_sel;        /* Settings-Menue (SYSTEM) und gewaehlte Zeile */
static uint32_t brw, brw_kind, brw_cur, brw_top;   /* Browser (Encoder oben klicken): 0 Modelle, 1 IRs */
static uint32_t ned, ned_pos;                      /* Namenseditor (SAVE): Cursorposition */
static char ned_buf[16];
#define NOT_DBG() do { if (dbg || stm || brw || ned || BIG_ON()) return; } while (0)
static const uint8_t knob_par[6] = {0, 6, 1, 2, 3, 5};   /* Regler -> Parameter: Gain, Thr, Bass, Mid, Treb; 0xFF = Vol-Poti */
static const char *const knob_lbl[6] = {"Gain", "Gate", "Bass", "Mid", "Treb", "Volume"};

static uint32_t msg_until;
static const char *msg_txt;
static uint16_t msg_col;

static void rect(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c) {
    if (w && h) fill_rect(x, y, w, h, c);
}
static void frame(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c) {
    rect(x, y, w, 1, c); rect(x, y + h - 1, w, 1, c);
    rect(x, y, 1, h, c); rect(x + w - 1, y, 1, h, c);
}
/* Text an beliebiger Pixelposition, Vergroesserung sc, auf n Zeichen mit Hintergrund aufgefuellt */
static void text_px(uint32_t x, uint32_t y, const char *s, uint16_t fg, uint16_t bg, uint32_t sc, uint32_t n) {
    for (uint32_t i = 0; i < n && x + 8 * sc <= 320; i++, x += 8 * sc) {
        char ch = *s ? *s++ : ' ';
        if (ch < 32 || ch > 126) ch = '?';
        const unsigned char *g = font8x16[ch - 32];
        set_window(x, y, 8 * sc, 16 * sc);
        for (uint32_t yy = 0; yy < 16; yy++) {
            for (uint32_t sy = 0; sy < sc; sy++) {
                for (uint32_t xx = 0; xx < 8; xx++) {
                    const uint16_t c = (g[yy] & (0x80u >> xx)) ? fg : bg;
                    for (uint32_t sx = 0; sx < sc; sx++) { data(c >> 8); data(c); }
                }
            }
        }
    }
}
static uint32_t slen(const char *s) { uint32_t n = 0; while (s[n]) n++; return n; }
static void line(uint32_t row, const char *s, uint16_t fg) { text_px(0, row * 16, s, fg, BLACK, 1, 40); }

static const char *amp_name(uint32_t t) { return t < n_amp ? nm_amp[t] : "(no model)"; }
static const char *cab_name(uint32_t t) { return t < n_cab ? nm_cab[t] : "(no IR)"; }
static uint16_t *par_ptr(uint32_t k) { return k < 6 ? &blk[B_AMP].p[k] : &blk[B_NS].p[k - 6]; }
static void par_send(uint32_t k) { if (k < 6) send_par(B_AMP, k); else send_par(B_NS, k - 6); }
static uint32_t sel_knob_par(void) { return knob_par[sel_par - 2]; }   /* nur fuer sel_par >= 2 */

/* Winkel (Grad, -180..180, 0 = oben, im Uhrzeigersinn) von (dx, up), Naeherung ohne Gleitkomma */
static int atan_deg(uint32_t n, uint32_t d) {          /* n <= d, 0..45 Grad */
    const int t = (int)((n << 10) / d);
    return (45 * t) / 1024 + (16 * t * (1024 - t)) / (1024 * 1024);
}
static int ang_deg(int dx, int up) {
    const uint32_t ax = (uint32_t)(dx < 0 ? -dx : dx), au = (uint32_t)(up < 0 ? -up : up);
    int base = ax <= au ? (au ? atan_deg(ax, au) : 0) : 90 - atan_deg(au, ax);
    if (up < 0) base = 180 - base;
    return dx < 0 ? -base : base;
}

/* Regler 44x44, einfach: farbiger Ring bis zum Wert, Rest dunkel, innen eine ruhige Scheibe mit kleinem Punkt am Wert */
static void draw_knob44(uint32_t x, uint32_t y, uint32_t v, uint16_t acc, uint16_t dot) {
    const int av = -135 + (int)((v > 100 ? 100u : v) * 27u / 10u);
    set_window(x, y, 44, 44);
    for (int py = 0; py < 44; py++) {
        for (int px = 0; px < 44; px++) {
            const int dx = 2 * px - 43, dy = 2 * py - 43, r2 = dx * dx + dy * dy;
            uint16_t c = BLACK;
            if (r2 <= 1849) {
                if (r2 > 1225) {                                 /* Ring */
                    const int a = ang_deg(dx, -dy);
                    if (a >= -135 && a <= 135) c = (a <= av) ? acc : C_OFF;
                } else {
                    c = C_PANEL;
                    if (r2 >= 500 && r2 <= 900) {                /* Punkt */
                        const int a = ang_deg(dx, -dy) - av;
                        if (a >= -9 && a <= 9) c = dot;
                    }
                }
            }
            data(c >> 8); data(c);
        }
    }
}

/* Regler k (0..5) mit Beschriftung oben, Wert unten. NS/EQ-Zustand zeigen die LEDs am Geraet, daher kein Schalter hier. */
static void draw_knob_ex(uint32_t k, uint32_t full) {
    NOT_DBG();
    const uint32_t x = 4 + k * 52, par = knob_par[k], sel = sel_par == k + 2, vol = par == 5;       /* vol = Patch-Pegel */
    const uint32_t gate = par == 6, eq = par >= 1 && par <= 3, on = vol ? 1u : (gate ? blk[B_NS].on : (eq ? blk[B_EQ].on : blk[B_AMP].on));
    const uint16_t acc = on ? GREEN : GREY;
    const uint32_t v = *par_ptr(par);
    if (full) {                                          /* Rahmen/Beschriftung nur bei Auswahl- oder Schalterwechsel */
        rect(x, 38, 52, 88, BLACK);
        if (sel) frame(x, 38, 52, 88, WHITE);
        text_px(x + (52 - slen(knob_lbl[k]) * 8) / 2, 41, knob_lbl[k], on ? WHITE : GREY, BLACK, 1, slen(knob_lbl[k]));
    }
    draw_knob44(x + 4, 58, v, acc, on ? WHITE : GREY);
    char b[6], *o = b;
    if (gate) { int db = -80 + (int)(v * 60u / 100u); *o++ = '-'; o = apl(o, (uint32_t)-db); o = ap(o, "dB"); }
    else if (vol) { int db = -36 + (int)(v * 36u / 100u); if (db < 0) { *o++ = '-'; o = apl(o, (uint32_t)-db); } else *o++ = '0'; o = ap(o, "dB"); }
    else o = apl(o, v);
    *o = 0;
    char c[6] = {' ', ' ', ' ', ' ', ' ', 0};             /* feste Breite, mittig: alter Text wird ueberschrieben, kein Loeschen noetig */
    const uint32_t bl = slen(b), off = (5 - bl) / 2;
    for (uint32_t i = 0; i < bl; i++) c[off + i] = b[i];
    text_px(x + (52 - 5 * 8) / 2, 105, c, on ? WHITE : GREY, BLACK, 1, 5);
}
static void draw_knob(uint32_t k) { draw_knob_ex(k, 1); }
/* Auswahlwechsel: nur den Rahmen umfaerben (kein Neuzeichnen der Kachel -> kein Flackern) */
static void draw_sel(uint32_t field, uint32_t on) {
    NOT_DBG();
    if (field >= 2 && field <= 7) frame(4 + (field - 2) * 52, 38, 52, 88, on ? WHITE : BLACK);
    else if (field == 0) frame(4, 128, 312, 18, on ? WHITE : C_PANEL);
    else if (field == 1) frame(4, 150, 312, 18, on ? WHITE : C_PANEL);
    else if (field == 8) frame(4, 172, 312, 18, on ? WHITE : C_PANEL);
}
static void draw_knob_val(uint32_t k) { draw_knob_ex(k, 0); }
static void draw_amp_params(void) { for (uint32_t k = 0; k < 6; k++) draw_knob(k); }
static void draw_gate(void) { draw_knob(1); }

/* Leiste 288x24 mit Name und Schalter */
static void draw_bar(uint32_t y, const char *lbl, const char *name, uint32_t on, uint32_t sel, uint16_t col) {
    (void)col;
    rect(4, y, 312, 18, C_PANEL);
    if (sel) frame(4, y, 312, 18, WHITE);
    text_px(10, y + 1, lbl, on ? GREEN : GREY, C_PANEL, 1, 5);
    text_px(54, y + 1, name, on ? WHITE : GREY, C_PANEL, 1, 27);
    rect(280, y + 3, 28, 12, on ? GREEN : C_OFF);
    rect(on ? 296 : 282, y + 5, 10, 8, on ? BLACK : GREY);
}
static void draw_amp(void) { NOT_DBG(); draw_bar(128, "NAM", amp_name(blk[B_AMP].type), blk[B_AMP].on, sel_par == 0, C_ORG); }
static void draw_cab(void) {
    NOT_DBG();
    draw_bar(150, "CAB L", cab_name(blk[B_CAB].type), blk[B_CAB].on, sel_par == 1, C_BLUE);
    draw_bar(172, "CAB R", cab_r ? cab_name(cab_r - 1) : "= same as left", blk[B_CAB].on, sel_par == 8, C_BLUE);
}

static void draw_vol(void) {                                        /* Lautstaerke (Vol-Poti) als Prozent, feste Breite: kein Loeschen noetig */
    NOT_DBG();
    char b[5] = {' ', ' ', ' ', ' ', 0}, *o = b;
    o = apl(o, master_val); *o++ = '%';                              /* Rest bleibt Leerzeichen: ueberschreibt alte Ziffern */
    text_px(24, 220, b, WHITE, BLACK, 1, 4);
}
static uint8_t d_load = 254;
static void draw_load(void) {                                       /* Chip-Symbol + Rechenlast des RT in % (rechts in der Statuszeile) */
    NOT_DBG();
    d_load = m_load;
    rect(260, 220, 56, 16, BLACK);
    if (m_load > 127) return;                                       /* noch keine Messung */
    const uint16_t c = GREEN;                                       /* Symbol gruen wie das Lautsprecher-Symbol, Zahl weiss wie die Lautstaerke */
    rect(264, 224, 10, 8, c); rect(266, 226, 6, 4, BLACK);          /* Gehaeuse + Die */
    for (uint32_t k = 0; k < 3; k++) { rect(266 + k * 3, 222, 1, 2, c); rect(266 + k * 3, 232, 1, 2, c); }
    rect(262, 225, 2, 1, c); rect(262, 228, 2, 1, c); rect(274, 225, 2, 1, c); rect(274, 228, 2, 1, c);
    char b[6], *o = b; o = apl(o, m_load); *o++ = '%'; *o = 0;
    text_px(279, 220, b, WHITE, BLACK, 1, slen(b));
}
/* Pedal in der Mitte der Statuszeile: Symbol, Ziel (IN/OUT), Balken, Prozent; grau mit "Off", wenn das Preset das Pedal nicht nutzt */
static uint32_t st_ped;                                              /* 1 = die Statuszeile zeigt gerade das Pedal (keine Meldung) */
static void draw_ped(uint32_t full) {
    NOT_DBG();
    if (!st_ped) return;
    if (full) {
        const uint16_t c = ped_mode ? GREEN : GREY;
        rect(76, 233, 18, 2, c); rect(83, 229, 4, 4, c);             /* Bodenplatte, Gelenk */
        for (uint32_t k = 0; k < 18; k++) rect(76 + k, 229 - k / 3, 1, 3, c);   /* schraege Trittflaeche */
        text_px(100, 220, !ped_mode ? "Off" : (ped_tgt ? "IN" : "OUT"), ped_mode ? WHITE : GREY, BLACK, 1, 3);
    }
    if (!ped_mode) return;
    const uint32_t pc = ped_val * 100u / 4095u, w = ped_val * 64u / 4095u;
    rect(130, 224, w, 8, GREEN); rect(130 + w, 224, 64 - w, 8, C_OFF);
    char b[6], *o = b; o = apl(o, pc); *o++ = '%'; *o = 0;
    text_px(200, 220, b, WHITE, BLACK, 1, 4);                        /* feste Breite: ueberschreibt alte Ziffern */
}
static void draw_status(void) {
    NOT_DBG();
    char b[40], *o = b;
    uint16_t col = GREEN;
    uint32_t ped = 0;
    if (msg_until && (int32_t)(msg_until - g_ms) > 0) {
        o = ap(o, msg_txt); col = msg_col;
    } else if (!rt_ok) {
        o = ap(o, "RT wait "); o = apn(o, hs_tries == 0xFFFFu ? 0 : hs_tries, 2); col = WHITE;
    } else if (!(m_fl & 4u)) {
        o = ap(o, (m_fl & 8u) ? "Model invalid" : "No model: bypass"); col = RED;
    } else {
        ped = 1;                                                    /* nichts zu melden: Pedalanzeige */
    }
    *o = 0;
    rect(4, 220, 312, 16, BLACK);
    /* Lautsprecher-Symbol: Gehaeuse + sich oeffnender Trichter */
    rect(6, 225, 4, 6, GREEN);
    rect(10, 224, 1, 8, GREEN); rect(11, 223, 1, 10, GREEN); rect(12, 222, 1, 12, GREEN); rect(13, 221, 1, 14, GREEN);
    draw_vol();
    draw_load();
    st_ped = ped;
    if (ped) draw_ped(1); else text_px(190 - slen(b) * 4, 220, b, col, BLACK, 1, slen(b));
}

static uint32_t big_force;                                           /* 1 = Grossanzeige komplett neu zeichnen */
static void draw_big(void) {                                        /* nur Presetnummer gross in Gruen, darunter der Name */
    static uint32_t last_p = 0xFFFFu; static char last_n[17];
    char nm[17]; uint32_t n = 0;
    for (uint32_t k = 0; k < 16; k++) { nm[k] = presets[cur_preset].name[k]; if (nm[k] && nm[k] != ' ') n = k + 1; }
    nm[n] = 0;
    uint32_t same = !big_force && last_p == cur_preset;
    for (uint32_t k = 0; k <= n && same; k++) if (last_n[k] != nm[k]) same = 0;
    if (same) return;
    big_force = 0; last_p = cur_preset;
    for (uint32_t k = 0; k <= n; k++) last_n[k] = nm[k];
    fill_rect(0, 0, 320, 240, BLACK);
    char nb[4], *o = nb; o = apl(o, cur_preset + 1); *o = 0;
    const uint32_t w = slen(nb) * 80u;
    text_px((320u - w) / 2u, 16, nb, GREEN, BLACK, 10, slen(nb));
    if (n) text_px((320u - n * 16u) / 2u, 188, nm, WHITE, BLACK, 2, n);
}
/* Kleines Lautstaerke-Overlay unten in der Grossanzeige (nur Poti/Pedal), verschwindet nach OVL_MS von selbst */
#define OVL_MS 1500u
static uint32_t ovl_until;
static void draw_vol_ovl(uint32_t pedal) {
    if (!BIG_ON() || dbg || stm || brw || ned) return;
    char b[12] = {0}, *o = b;
    if (pedal) { o = ap(o, "Pedal "); o = apl(o, ped_val * 100u / 4095u); }
    else o = apl(o, master_val);
    *o++ = '%';
    const uint32_t n = slen(b), w = (pedal ? 0u : 18u) + n * 8u, x0 = (320u - w) / 2u;
    rect(60, 222, 200, 16, BLACK);
    if (!pedal) {                                                  /* Lautsprecher-Symbol wie in der Statuszeile */
        rect(x0, 227, 4, 6, GREEN); rect(x0 + 4, 226, 1, 8, GREEN); rect(x0 + 5, 225, 1, 10, GREEN);
        rect(x0 + 6, 224, 1, 12, GREEN); rect(x0 + 7, 223, 1, 14, GREEN);
    }
    text_px(x0 + (pedal ? 0u : 18u), 222, b, WHITE, BLACK, 1, n);
    ovl_until = (g_ms + OVL_MS) | 1u;
}
static void draw_preset(void) {
    if (BIG_ON() && !(dbg || stm || brw || ned)) { draw_big(); return; }
    NOT_DBG();
    char nb[3]; fmt_dec(nb, cur_preset + 1, 2); nb[2] = 0;
    const uint16_t bc = GREEN;                              /* immer gruen (Nutzerwunsch); geaendert/gespeichert zeigt nur die Debug-Ansicht */
    text_px(16, 2, nb, bc, BLACK, 2, 2);                   /* nur die Ziffern, kein Kasten; weiss = geaendert */
    char nm[17];
    uint32_t n = 0;
    for (uint32_t k = 0; k < 16; k++) { nm[k] = presets[cur_preset].name[k]; if (nm[k] && nm[k] != ' ') n = k + 1; }
    nm[n] = 0;                                              /* ohne Namen bleibt der Titel leer */
    rect(58, 2, 262, 32, BLACK);
    if (n) text_px(60, 2, nm, WHITE, BLACK, 2, n);
}

/* Senkrechte Pegelbalken (41 Schritte a 4 px), nur bei Aenderung neu zeichnen (Bitbang-Display ist langsam) */
static uint8_t d_in = 255, d_out = 255, d_fl = 255;
static void meter_frame(uint32_t x, uint32_t w, const char *lbl) {
    rect(x, 196, w, 16, C_PANEL);
    text_px(x + 6, 196, lbl, GREY, C_PANEL, 1, slen(lbl));
}
static void draw_meter_h(uint32_t x0, uint8_t v) {                 /* 29 Schritte a 4 px; letzte 2 = Clip (rot) */
    const uint32_t f = ((uint32_t)v * 29u + 63u) / 127u, st = 4, y = 200;
    const uint32_t g = f > 27 ? 27 : f, re = f > 27 ? f - 27 : 0;
    rect(x0 + f * st, y, (29 - f) * st, 8, C_OFF);
    rect(x0, y, g * st, 8, GREEN);
    rect(x0 + g * st, y, re * st, 8, RED);
}
static void meters_draw(uint32_t force) {
    NOT_DBG();
    const uint8_t fi = (uint8_t)(((uint32_t)m_in * 29u + 63u) / 127u), fo = (uint8_t)(((uint32_t)m_out * 29u + 63u) / 127u);
    if (force) { meter_frame(4, 154, "IN"); meter_frame(162, 154, "OUT"); }
    const uint8_t fl = m_fl & 0x0Fu;
    if (force || fi != d_in) { d_in = fi; draw_meter_h(32, m_in); }
    if (force || fo != d_out) { d_out = fo; draw_meter_h(196, m_out); }
    if (force || fl != d_fl) { d_fl = fl; draw_gate(); draw_status(); }
    else if (m_load != d_load) draw_load();
}

static void show_msg(const char *m, uint16_t col);
static uint32_t mark_dirty_pending;
/* ---- Browser (Klick auf Encoder oben): vorhandene Modelle bzw. IRs aus dem Speicher ---- */
#define BRW_ROWS 11
static uint32_t brw_n(void) { return brw_kind ? n_cab : n_amp; }
static uint32_t brw_act(void) { return brw_kind == 2 ? (cab_r ? cab_r - 1 : 0xFFFFu) : (brw_kind ? blk[B_CAB].type : blk[B_AMP].type); }
static const char *brw_name(uint32_t i) { return brw_kind ? cab_name(i) : amp_name(i); }
static void brw_draw(void) {
    fill_rect(0, 0, 320, 240, BLACK);
    rect(16, 2, 288, 24, C_PANEL);
    text_px(24, 6, brw_kind == 2 ? "Impulse responses (right)" : (brw_kind ? "Impulse responses" : "Models"), brw_kind ? C_BLUE : C_ORG, C_PANEL, 1, 20);
    char c[8], *o = c; o = apn(o, brw_cur + 1, 2); *o++ = '/'; o = apn(o, brw_n(), 2); *o = 0;
    text_px(304 - 8 * slen(c) - 8, 6, c, GREY, C_PANEL, 1, slen(c));
    const uint32_t act = brw_act(), n = brw_n();
    for (uint32_t r = 0; r < BRW_ROWS; r++) {
        const uint32_t i = brw_top + r, y = 32 + r * 18;
        if (i >= n) break;
        const uint32_t cur = i == brw_cur;
        rect(16, y, 288, 18, cur ? C_PANEL : BLACK);
        if (cur) frame(16, y, 288, 18, CYAN);
        text_px(22, y + 1, i == act ? "*" : " ", GREEN, cur ? C_PANEL : BLACK, 1, 1);
        text_px(38, y + 1, brw_name(i), cur ? WHITE : GREY, cur ? C_PANEL : BLACK, 1, 32);
    }
    text_px(16, 228, "Turn: select   Press top: load", GREY, BLACK, 1, 33);
}
static void brw_open(uint32_t kind) {
    brw_kind = kind;
    const uint32_t n = brw_n();
    if (!n) { show_msg(kind ? "No IR in memory" : "No model in memory", RED); return; }
    brw_cur = kind == 2 ? (cab_r ? cab_r - 1 : blk[B_CAB].type) : (kind ? blk[B_CAB].type : blk[B_AMP].type);
    if (brw_cur >= n) brw_cur = 0;
    brw_top = brw_cur >= BRW_ROWS ? brw_cur - BRW_ROWS + 1 : 0;
    brw = 1;
    brw_draw();
}
static void draw_all(void);
static void brw_close(uint32_t apply) {
    brw = 0;
    if (apply) {
        const uint32_t bi = brw_kind ? B_CAB : B_AMP;
        if (brw_kind == 2) { if (cab_r != brw_cur + 1) { cab_r = brw_cur + 1; send_cab_r(); mark_dirty_pending = 1; } }
        else if (blk[bi].type != brw_cur) { blk[bi].type = (uint8_t)brw_cur; send_type(bi); mark_dirty_pending = 1; }
    }
    d_in = d_out = d_fl = 255;
    draw_all();
}
static void brw_step(int steps) {
    const int32_t n = (int32_t)brw_n();
    if (!n) return;
    int32_t c = ((int32_t)brw_cur + steps) % n;
    if (c < 0) c += n;
    brw_cur = (uint32_t)c;
    if (brw_cur < brw_top) brw_top = brw_cur;
    if (brw_cur >= brw_top + BRW_ROWS) brw_top = brw_cur - BRW_ROWS + 1;
    if (brw_cur == 0) brw_top = 0;
    brw_draw();
}

/* ---- Namenseditor (SAVE-Taste): Titel des Presets eingeben ----
 * Oben drehen = Zeichen an der Cursorposition, unten drehen = Cursor, Klick oben / SAVE = speichern, Klick unten = abbrechen */
static void preset_save_current(void);
static const char ned_cs[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_.+#/()&!";
static void ned_char(uint32_t i) {
    char c[2] = {ned_buf[i], 0};
    const uint32_t cur = i == ned_pos;
    text_px(32 + i * 16, 80, c, cur ? BLACK : WHITE, cur ? CYAN : BLACK, 2, 1);
    rect(32 + i * 16, 114, 16, 2, cur ? CYAN : C_OFF);
}
static void ned_draw(void) {
    fill_rect(0, 0, 320, 240, BLACK);
    rect(16, 2, 288, 28, C_PANEL);
    char nb[3]; fmt_dec(nb, cur_preset + 1, 2); nb[2] = 0;
    rect(16, 2, 40, 28, GREEN);
    text_px(20, 4, nb, BLACK, GREEN, 2, 2);
    text_px(66, 8, "Preset name", WHITE, C_PANEL, 1, 16);
    for (uint32_t i = 0; i < 16; i++) ned_char(i);
    text_px(16, 150, "Top knob: character", GREY, BLACK, 1, 20);
    text_px(16, 170, "Bottom knob: cursor", GREY, BLACK, 1, 20);
    text_px(16, 196, "Press top / SAVE: save", GREEN, BLACK, 1, 28);
    text_px(16, 214, "Press bottom: cancel", RED, BLACK, 1, 22);
}
static void ned_open(void) {
    for (uint32_t i = 0; i < 16; i++) { const char c = presets[cur_preset].name[i]; ned_buf[i] = (c >= 32 && c < 127) ? c : ' '; }
    ned_pos = 0; ned = 1;
    ned_draw();
}
static void ned_close(uint32_t save) {
    ned = 0;
    if (save) {
        for (uint32_t i = 0; i < 16; i++) presets[cur_preset].name[i] = ned_buf[i];
    }
    d_in = d_out = d_fl = 255;
    draw_all();
    if (save) preset_save_current();
}
static void ned_step(int steps) {                       /* Zeichen weiterschalten */
    int32_t n = (int32_t)(sizeof ned_cs - 1), k = 0;
    for (int32_t i = 0; i < n; i++) if (ned_cs[i] == ned_buf[ned_pos]) { k = i; break; }
    k = (k + steps) % n;
    if (k < 0) k += n;
    ned_buf[ned_pos] = ned_cs[k];
    ned_char(ned_pos);
}
static void ned_move(int steps) {                       /* Cursor bewegen */
    const uint32_t old = ned_pos;
    int32_t c = ((int32_t)ned_pos + steps) % 16;
    if (c < 0) c += 16;
    ned_pos = (uint32_t)c;
    ned_char(old); ned_char(ned_pos);
}

/* ---- Debug-Ansicht (SYSTEM-Taste): alles als Text ---- */
static void debug_draw(void) {
    char b[41], *o;
    o = b; o = ap(o, "DEBUG  GD32 v0.13  SYSTEM = menu"); *o = 0; line(0, b, GREEN);
    o = b; o = ap(o, "RT "); o = ap(o, rt_ok ? "OK" : "wait"); o = ap(o, "  hs "); o = apn(o, hs_tries == 0xFFFFu ? 0 : hs_tries, 2);
    o = ap(o, "  tx "); o = apn(o, tx_frames % 100000u, 5); *o = 0; line(2, b, rt_ok ? GREEN : YELLOW);
    int di = (int)((uint32_t)m_in * 60u / 127u) - 60, dO = (int)((uint32_t)m_out * 60u / 127u) - 60;
    o = b; o = ap(o, "IN "); *o++ = di < 0 ? '-' : ' '; o = apn(o, (uint32_t)(di < 0 ? -di : di), 2);
    o = ap(o, " dB  OUT "); *o++ = dO < 0 ? '-' : ' '; o = apn(o, (uint32_t)(dO < 0 ? -dO : dO), 2); o = ap(o, " dB"); *o = 0; line(3, b, WHITE);
    o = b; o = ap(o, "flags "); o = apn(o, m_fl & 15u, 2); o = ap(o, (m_fl & 1u) ? " gate open" : " gate closed");
    o = ap(o, (m_fl & 2u) ? " CLIP" : ""); *o = 0; line(4, b, WHITE);
    o = b; o = ap(o, "Model "); o = ap(o, (m_fl & 4u) ? "active" : "none"); o = ap(o, "  Pack "); o = ap(o, (m_fl & 8u) ? "ok" : "missing");
    o = ap(o, "  n "); o = apn(o, n_amp, 2); o = ap(o, "/"); o = apn(o, n_cab, 2); *o = 0; line(5, b, WHITE);
    o = b; o = ap(o, "rx "); o = apn(o, rx_bytes % 100000u, 5); o = ap(o, " E5 "); o = apn(o, rx_e5 % 100000u, 5);
    o = ap(o, " err "); o = apn(o, (rx_ore + rx_fe + rx_ne) % 1000u, 3); o = ap(o, " hs+"); o = apn(o, rx_rehs % 100u, 2); *o = 0; line(6, b, WHITE);
    o = b; o = ap(o, "Pedal "); o = ap(o, ped_mode ? "on " : "off"); o = ap(o, " raw "); o = apn(o, ped_raw, 4);
    o = ap(o, " min "); o = apn(o, ped_min > 4095u ? 0 : ped_min, 4); o = ap(o, " max "); o = apn(o, ped_max, 4); *o = 0; line(7, b, YELLOW);
    o = b; o = ap(o, "Pedal value "); o = apn(o, ped_val * 100u / 4095u, 3); o = ap(o, "%  Vol "); o = apn(o, master_val, 3); o = ap(o, " r"); o = apn(o, master_raw, 4); *o = 0; line(8, b, YELLOW);
    o = b; o = ap(o, "Preset "); o = apn(o, cur_preset + 1, 2); o = ap(o, preset_dirty ? " modified" : " saved");
    o = ap(o, "  MIDI channel "); o = apn(o, midi_ch + 1, 2); *o = 0; line(10, b, WHITE);
    o = b; o = ap(o, "Preset flash "); o = ap(o, store_base ? "ok" : "missing"); o = ap(o, "  Seq "); o = apn(o, store_seq % 10000u, 4); *o = 0; line(11, b, WHITE);
    o = b; o = ap(o, "USB rst"); o = apn(o, g_usb.resets % 1000, 3); o = ap(o, " set"); o = apn(o, g_usb.setups % 1000, 3);
    o = ap(o, " cfg"); o = apn(o, g_usb.configured % 100, 2); o = ap(o, " sx"); o = apn(o, g_usb.sysex_rx % 1000, 3);
    o = ap(o, " e"); o = apn(o, g_usb.errors % 100, 2); *o = 0; line(13, b, g_usb.configured ? GREEN : YELLOW);
}
static void draw_all(void);
static int presets_commit(void);
static void mark_dirty(void);
static void show_msg(const char *m, uint16_t col);
static void ped_set_mode(uint32_t m);
static void ped_reset(void);


/* ---- Stimmgeraet (dbg == 2): RT schickt E7 hz_hi hz_lo conf (0,1 Hz), Ausgang ist waehrenddessen stumm (FB 88) ---- */
static uint32_t tun_hz10, tun_conf, tun_ms, tun_valid_ms;
static int32_t tun_c10;                                             /* geglaettete Abweichung in 0,1 Cent */
static int tun_note = -1; static uint16_t tun_col; static int32_t tun_pos = 9999;
#include "tun_calc.h"
static void tun_scale(int32_t pos, uint16_t col) {                  /* Skala -50..+50 Cent, Nadel bei pos (Pixel, 160 = Mitte) */
    rect(20, 176, 280, 32, BLACK);
    rect(20, 191, 280, 2, C_OFF);
    for (int k = -5; k <= 5; k++) rect((uint32_t)(160 + k * 28) - (k ? 0u : 1u), k ? 184u : 178u, k ? 1u : 3u, k ? 16u : 28u, k ? C_OFF : GREY);
    if (pos != 9999) rect((uint32_t)pos - 3u, 178, 7, 28, col);
}
static void tun_show(int n) {
    const int32_t c = tun_c10;
    const uint16_t col = (n >= 0 && c >= -40 && c <= 40) ? GREEN : WHITE;
    if (n != tun_note || col != tun_col) {
        tun_note = n; tun_col = col;
        rect(0, 20, 320, 152, BLACK);
        if (n < 0) text_px(88, 60, "--", GREY, BLACK, 9, 2);
        else {
            static const char *const nm[12] = {"C", "C", "D", "D", "E", "F", "F", "G", "G", "A", "A", "B"};
            const uint32_t j = (uint32_t)n % 12u, o = (uint32_t)n / 12u;
            text_px(108, 24, nm[j], col, BLACK, 9, 1);
            if ((0x54Au >> j) & 1u) text_px(180, 24, "#", col, BLACK, 4, 1);
            char d[2] = {(char)('0' + (o > 9 ? 9 : o)), 0};
            text_px(180, 104, d, col, BLACK, 4, 1);
        }
        tun_pos = 9999;
    }
    int32_t pos = 9999;
    if (n >= 0) { int32_t cc = c > 500 ? 500 : (c < -500 ? -500 : c); pos = 160 + cc * 7 / 25; }
    if (pos != tun_pos) { tun_pos = pos; tun_scale(pos, col); }
    char b[12] = "         ", *o = b;
    if (n >= 0) { o = apl(o, tun_hz10 / 10u); *o++ = '.'; *o++ = (char)('0' + tun_hz10 % 10u); o = ap(o, " Hz"); }
    text_px(112, 216, b, GREY, BLACK, 1, 9);
}
static void tun_open(void) {
    dbg = 2; tun_note = -2; tun_col = 0; tun_pos = 9999; tun_ms = 0; tun_valid_ms = g_ms; tun_c10 = 0;
    fill_rect(0, 0, 320, 240, BLACK);
    text_px(8, 2, "TUNER", GREY, BLACK, 1, 5);
    text_px(320 - 8 - 8 * 22, 2, "any key / knob to exit", GREY, BLACK, 1, 22);
    send_frame(0xFB, 0x88, 1);                                      /* RT: Tuner an, Ausgang stumm */
    tun_show(-1);
}
static void tun_close(void) {
    send_frame(0xFB, 0x88, 0);
    dbg = 0; tun_note = -1;
    d_in = d_out = d_fl = 255; draw_all();
}
static void tun_service(void) {
    static uint32_t last;
    if ((uint32_t)(g_ms - last) < 50u) return;
    last = g_ms;
    if (tun_ms && (uint32_t)(g_ms - tun_ms) < 600u && tun_conf >= 20u && tun_hz10 >= 164u && tun_hz10 < 14000u) {
        int32_t c; const int n = tun_calc(tun_hz10, &c);
        if (n >= 0) {
            tun_c10 = (n == tun_note) ? (tun_c10 * 2 + c) / 3 : c;   /* gleiche Note: glaetten */
            tun_valid_ms = g_ms; tun_show(n);
            return;
        }
    }
    if (tun_note != -1 && (uint32_t)(g_ms - tun_valid_ms) > 600u) tun_show(-1);   /* Ton weg: kurz halten, dann "--" */
}

/* ---- Settings-Menue (SYSTEM) ---- */
#define N_SET 11
static const uint8_t stm_ord[N_SET] = {4, 5, 6, 10, 0, 1, 2, 3, 7, 9, 8};   /* Reihenfolge der Zeilen: Pedal zuerst */
static void stm_draw(void) {
    char b[41], *o;
    static const char *const lbl[N_SET] = { "MIDI channel", "MIDI send PC", "MIDI receive PC", "MIDI CC", "Pedal (this preset)", "Pedal controls", "Recalibrate pedal", "Cab simulation", "Debug view", "Tuner", "Input level" };
    o = b; o = ap(o, "SETTINGS"); *o = 0; line(0, b, GREEN);
    for (uint32_t r = 0; r < N_SET; r++) {
        const uint32_t i = stm_ord[r];
        o = b; *o++ = (r == stm_sel) ? '>' : ' '; *o++ = ' '; o = ap(o, lbl[i]);
        while (o < b + 22) *o++ = ' ';
        if (i == 0) { if (midi_ch >= 16) o = ap(o, "Omni"); else o = apn(o, midi_ch + 1, 2); }
        else if (i == 1) o = ap(o, (set_flags & SF_NO_SEND) ? "Off" : "On");
        else if (i == 2) o = ap(o, (set_flags & SF_NO_RECV) ? "Off" : "On");
        else if (i == 3) o = ap(o, (set_flags & SF_NO_CC) ? "Off" : "On");
        else if (i == 4) o = ap(o, ped_mode ? "On" : "Off");
        else if (i == 5) o = ap(o, ped_tgt ? "Input" : "Output");
        else if (i == 7) o = ap(o, blk[B_CAB].on ? "On" : "Off");
        else if (i == 10) { if (in_trim) *o++ = in_trim < 0 ? '-' : '+'; o = apl(o, (uint32_t)(in_trim < 0 ? -in_trim : in_trim)); o = ap(o, " dB"); }
        else o = ap(o, "press");
        *o = 0;
        line(2 + r, b, r == stm_sel ? CYAN : WHITE);
    }
    line(13, "Top: change   Bottom: select/back", GREY);
    o = b; o = ap(o, "GD32 v"); o = apl(o, FW_VMAJOR); *o++ = '.'; o = apl(o, FW_VMINOR); o = ap(o, "   RT ");
    if (rt_ver_ok) { *o++ = 'v'; o = apl(o, rt_vmaj); *o++ = '.'; o = apl(o, rt_vmin); } else o = ap(o, "--");
    *o = 0; line(14, b, WHITE);
}
static void stm_open(void) { stm = 1; fill_rect(0, 0, 320, 240, BLACK); stm_draw(); }
static void stm_close(void) {
    stm = 0; dbg = 0;
    if (set_changed) { set_changed = 0; int r = presets_commit(); show_msg(r == 0 ? "Settings saved" : "Save failed", r == 0 ? GREEN : RED); }
    if (ped_edit && preset_dirty) show_msg("SAVE to keep it", WHITE);   /* Pedal gehoert zum Preset: erst SAVE speichert es */
    ped_edit = 0;
    d_in = d_out = d_fl = 255; draw_all();
}
static void stm_change(int steps, uint32_t press) {
    switch (stm_ord[stm_sel]) {
    case 0: { int32_t c = ((int32_t)midi_ch + steps) % 17; if (c < 0) c += 17; midi_ch = (uint32_t)c; set_changed = 1; break; }
    case 1: if (steps || press) { set_flags ^= SF_NO_SEND; set_changed = 1; } break;
    case 2: if (steps || press) { set_flags ^= SF_NO_RECV; set_changed = 1; } break;
    case 3: if (steps || press) { set_flags ^= SF_NO_CC; set_changed = 1; } break;
    case 4: if (steps || press) { ped_set_mode(!ped_mode); mark_dirty(); ped_edit = 1; } break;
    case 5: if (steps || press) { ped_edit = 1; ped_tgt ^= 1u; send_frame(0xFB, 0x87, ped_tgt); mark_dirty(); } break;
    case 6: if (press) ped_reset(); break;
    case 7: if (steps || press) { blk[B_CAB].on ^= 1u; cab_sync(); send_type(B_CAB); leds_update(); } break;
    case 10: {
        int32_t t = in_trim + steps;
        if (press) t = 0;                                               /* Druck = zurueck auf 0 dB */
        t = t < -IN_TRIM_MAX ? -IN_TRIM_MAX : (t > IN_TRIM_MAX ? IN_TRIM_MAX : t);
        if (t != in_trim) { in_trim = t; send_in_trim(); set_changed = 1; }
        break;
    }
    case 9: if (press) { stm = 0; tun_open(); return; } break;
    case 8: if (press) { stm = 0; dbg = 1; fill_rect(0, 0, 320, 240, BLACK); debug_draw(); return; } break;
    }
    stm_draw();
}
static void sys_press(void) {                                   /* SYSTEM: Menue auf/zu, aus der Debug-Ansicht zurueck ins Menue */
    if (dbg == 2) tun_close();
    else if (dbg) { dbg = 0; stm_open(); }
    else if (stm) stm_close();
    else stm_open();
}
static void draw_usb(void) {
    static uint32_t last = 0xFFu;
    if (last != g_usb.configured) { last = g_usb.configured; draw_status(); }
}

/* ---- SysEx <-> RT1052-Upload-Protokoll (Rahmen FD ..., siehe firmware/src/ota.h) ----
 * SysEx: F0 7D 'O' 'G' <cmd> <daten 7-Bit-kodiert> F7
 *   01 PING -> 41 ver_major ver_minor
 *   20 RT   -> 21: Nutzdaten ist ein kompletter FD-Rahmen (7-Bit-kodiert), Antwort ebenso (oder 7F bei Timeout) */
static uint32_t enc7(const uint8_t *s, uint32_t n, uint8_t *d) {      /* 7 Byte -> 8 Byte (MSBs vorweg) */
    uint32_t o = 0;
    for (uint32_t i = 0; i < n; i += 7) {
        uint32_t k = n - i < 7 ? n - i : 7;
        uint8_t msb = 0;
        for (uint32_t j = 0; j < k; j++) {
            msb |= (uint8_t)((s[i + j] >> 7) << j);
        }
        d[o++] = msb;
        for (uint32_t j = 0; j < k; j++) {
            d[o++] = s[i + j] & 0x7F;
        }
    }
    return o;
}

static uint32_t dec7(const uint8_t *s, uint32_t n, uint8_t *d) {
    uint32_t o = 0;
    for (uint32_t i = 0; i < n; i += 8) {
        uint32_t k = n - i < 8 ? n - i : 8;
        uint8_t msb = s[i];
        for (uint32_t j = 1; j < k; j++) {
            d[o++] = (uint8_t)(s[i + j] | (((msb >> (j - 1)) & 1u) << 7));
        }
    }
    return o;
}

/* Rahmen an den RT senden und die FD-Antwort einsammeln. Rueckgabe: Laenge der Antwort, 0 bei Timeout */
static uint32_t rt_transact(const uint8_t *req, uint32_t n, uint8_t *rep, uint32_t max, uint32_t timeout_ms) {
    rxr = rxw;                              /* alte Bytes verwerfen */
    for (uint32_t i = 0; i < n; i++) {
        uart_tx(req[i]);
    }
    uint32_t t0 = g_ms, have = 0, need = 0;
    while ((uint32_t)(g_ms - t0) < timeout_ms) {
        while (rxr != rxw) {
            uint8_t b = rxbuf[rxr++ & (RXBUF - 1)];
            if (have == 0 && b != 0xFD) {
                continue;
            }
            if (have < max) {
                rep[have++] = b;
            }
            if (have == 4) {
                need = 6u + (rep[2] | ((uint32_t)rep[3] << 8));
                if (need > max) {
                    return 0;
                }
            }
            if (have >= 4 && have >= need) {
                return have;
            }
        }
    }
    return 0;
}

/* ---- Presets: 32 Stueck im Flash der GD32 (letzte 4 KB, zwei Seiten A/B mit Folgenummer und CRC32) ----
 * Die Seiten liegen weit hinter der App und werden nur beim Speichern beschrieben. Ein GD32-Update kann sie loeschen
 * (der Editor sichert/laedt Presets als Datei). */

#define FMC_KEYR REG32(0x40022004u)
#define FMC_SR   REG32(0x4002200Cu)
#define FMC_CR   REG32(0x40022010u)
#define FMC_AR   REG32(0x40022014u)
#define PSTORE_MAGIC 0x5350474Fu /* 'OGPS' */
#define PCAL_MAGIC 0x4C414350u   /* 'PCAL' */
#define PED_SPAN 400u            /* kleinster gueltiger Regelweg (ADC-Schritte) */
#define PAGE_SZ 2048u
_Static_assert(sizeof(PStoreHdr) + N_PRESETS * sizeof(Preset) + sizeof(PCal) <= PAGE_SZ, "store fits one page");

static uint32_t crc32_buf(const uint8_t *p, uint32_t n) {
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *p++;
        for (int k = 0; k < 8; k++) {
            c = (c >> 1) ^ (0xEDB88320u & (uint32_t)-(int32_t)(c & 1u));
        }
    }
    return ~c;
}

static int fl_wait(void) {
    while (FMC_SR & 1u) {
    }
    uint32_t e = FMC_SR & 0x14u;
    FMC_SR = 0x34u;
    return e ? -1 : 0;
}
static void fl_unlock(void) {
    if (FMC_CR & 0x80u) {
        FMC_KEYR = 0x45670123u;
        FMC_KEYR = 0xCDEF89ABu;
    }
}
static int fl_erase(uint32_t a) {
    fl_unlock();
    FMC_CR = 2u;
    FMC_AR = a;
    FMC_CR = 2u | 0x40u;
    int r = fl_wait();
    FMC_CR = 0x80u;
    return r;
}
static int fl_prog(uint32_t a, const uint8_t *d, uint32_t n) {
    fl_unlock();
    FMC_CR = 1u;
    int r = 0;
    for (uint32_t i = 0; i < n && !r; i += 2) {
        *(volatile uint16_t *)(a + i) = (uint16_t)(d[i] | (d[i + 1] << 8));
        r = fl_wait();
    }
    FMC_CR = 0x80u;
    return r;
}

static void preset_defaults(uint32_t i, Preset *p) {
    for (uint32_t k = 0; k < 16; k++) p->name[k] = ' ';           /* ohne Namen zeigt der Titel nur die Nummer */
    if (i == 0) { const char *t = "NAM A2-Lite Demo"; for (uint32_t k = 0; t[k]; k++) p->name[k] = t[k]; }
    p->amp_on = 1; p->model = 0; p->cab_on = 1; p->ir = 0; p->ns_on = 0;
    static const uint8_t a[6] = {50, 50, 50, 50, 50, 80}, g[3] = {40, 35, 60};
    for (uint32_t k = 0; k < 6; k++) p->a[k] = a[k];
    for (uint32_t k = 0; k < 3; k++) p->g[k] = g[k];
    p->rsv[0] = p->rsv[1] = 0;
}

static const PStoreHdr *pstore_page(uint32_t k) { return (const PStoreHdr *)(store_base + k * PAGE_SZ); }
static int pstore_valid(uint32_t k) {
    const PStoreHdr *h = pstore_page(k);
    return h->magic == PSTORE_MAGIC && h->crc == crc32_buf((const uint8_t *)(h + 1), sizeof presets);
}

static const PCal *pcal_page(uint32_t k) { return (const PCal *)(store_base + k * PAGE_SZ + sizeof(PStoreHdr) + sizeof presets); }
static int pcal_ok(const PCal *c) { return c->magic == PCAL_MAGIC && c->crc == crc32_buf((const uint8_t *)c, 8) && c->max <= 4095u && c->max >= c->min + PED_SPAN; }

static void presets_init(void) {
    uint32_t kb = *(volatile uint16_t *)0x1FFFF7E0u;          /* Flashgroesse in KB */
    store_base = (kb >= 256 && kb <= 1024) ? 0x08000000u + kb * 1024u - 2u * PAGE_SZ : 0;
    int best = -1;
    if (store_base) {
        for (uint32_t k = 0; k < 2; k++) {
            if (pstore_valid(k) && (best < 0 || pstore_page(k)->seq > pstore_page((uint32_t)best)->seq)) best = (int)k;
        }
    }
    if (best >= 0) {
        const PStoreHdr *h = pstore_page((uint32_t)best);
        const Preset *src = (const Preset *)(h + 1);
        for (uint32_t i = 0; i < N_PRESETS; i++) presets[i] = src[i];
        cur_preset = h->cur < N_PRESETS ? h->cur : 0;
        midi_ch = h->midi_ch <= 16 ? h->midi_ch : 0;      /* 0..15 = Kanal 1..16, 16 = Omni */
        set_flags = h->flags & 31u;
        in_trim = (h->in_trim >= -IN_TRIM_MAX && h->in_trim <= IN_TRIM_MAX) ? h->in_trim : 0;
        store_seq = h->seq;
        const PCal *c = pcal_page((uint32_t)best);
        if (pcal_ok(c)) { ped_min = c->min; ped_max = c->max; }
    } else {
        for (uint32_t i = 0; i < N_PRESETS; i++) preset_defaults(i, &presets[i]);
        cur_preset = 0; midi_ch = 0; set_flags = 0; in_trim = 0; store_seq = 0;
    }
}

/* cal_only: nur die Pedal-Kalibrierung erneuern; Presets und Einstellungen bleiben, wie sie im Flash stehen (nichts Ungespeichertes mitnehmen).
 * 0 = ok, 1 = kein Flash fuer Presets, 2 = Schreibfehler */
static int store_write(uint32_t cal_only) {
    if (!store_base) return 1;
    static uint8_t buf[sizeof(PStoreHdr) + sizeof presets + sizeof(PCal)] __attribute__((aligned(4)));
    PStoreHdr *h = (PStoreHdr *)buf;
    Preset *dst = (Preset *)(h + 1);
    PCal *cal = (PCal *)(dst + N_PRESETS);
    const uint32_t old = store_seq & 1u;
    if (cal_only && pstore_valid(old) && pstore_page(old)->seq == store_seq) {
        const uint8_t *src = (const uint8_t *)pstore_page(old);
        for (uint32_t i = 0; i < sizeof(PStoreHdr) + sizeof presets; i++) buf[i] = src[i];
    } else {
        for (uint32_t i = 0; i < N_PRESETS; i++) dst[i] = presets[i];
        h->magic = PSTORE_MAGIC; h->cur = (uint8_t)cur_preset; h->midi_ch = (uint8_t)midi_ch; h->flags = (uint8_t)set_flags; h->in_trim = (int8_t)in_trim;
    }
    h->seq = store_seq + 1;
    h->crc = crc32_buf((const uint8_t *)dst, sizeof presets);
    const uint32_t cok = ped_max >= ped_min + PED_SPAN;
    cal->magic = cok ? PCAL_MAGIC : 0xFFFFFFFFu; cal->min = (uint16_t)ped_min; cal->max = (uint16_t)ped_max;
    cal->crc = crc32_buf((const uint8_t *)cal, 8);
    const uint32_t k = h->seq & 1u, a = store_base + k * PAGE_SZ;
    if (fl_erase(a) || fl_prog(a, buf, sizeof buf)) return 2;
    if (!pstore_valid(k) || pstore_page(k)->seq != h->seq) return 2;
    store_seq = h->seq;
    ped_cal_ms = 0;
    return 0;
}
static int presets_commit(void) { return store_write(0); }

/* Pedalwert 0..4095 aus dem ADC-Rohwert; ohne gueltige Kalibrierung voll offen */
static uint32_t ped_calc(void) {
    if (!ped_mode || ped_max < ped_min + PED_SPAN) return 4095u;
    const uint32_t v = ped_raw < ped_min ? ped_min : (ped_raw > ped_max ? ped_max : ped_raw);
    return (v - ped_min) * 4095u / (ped_max - ped_min);
}
static void ped_sync(void) { ped_val = ped_calc(); send_frame(0xFB, 0x80, ped_val); }   /* nach Preset-Wechsel, Ein/Aus, RT-Neustart */

static void preset_to_blk(const Preset *p) {
    blk[B_AMP].on = p->amp_on ? 1 : 0; blk[B_AMP].type = p->model;
    for (uint32_t j = 0; j < 6; j++) blk[B_AMP].p[j] = p->a[j] > 100 ? 100 : p->a[j];
    blk[B_CAB].on = (set_flags & SF_NO_CAB) ? 0 : 1; blk[B_CAB].type = p->ir;   /* Cab an/aus ist global */
    blk[B_NS].on = p->ns_on ? 1 : 0;
    ped_tgt = (p->rsv[0] >> 1) & 1u;
    ped_mode = (p->rsv[0] >> 2) & 1u;
    cab_r = p->rsv[1];
    blk[B_EQ].on = (p->rsv[0] & 1u) ? 0 : 1;                    /* rsv[0] = EQ aus (0 = an, auch fuer aeltere Speicherstaende) */
    for (uint32_t j = 0; j < 3; j++) blk[B_NS].p[j] = p->g[j] > 100 ? 100 : p->g[j];
}
static void blk_to_preset(Preset *p) {
    p->amp_on = blk[B_AMP].on; p->model = blk[B_AMP].type;
    for (uint32_t j = 0; j < 6; j++) p->a[j] = (uint8_t)blk[B_AMP].p[j];
    p->cab_on = blk[B_CAB].on; p->ir = blk[B_CAB].type;
    p->ns_on = blk[B_NS].on;
    p->rsv[0] = (uint8_t)((blk[B_EQ].on ? 0u : 1u) | (ped_tgt << 1) | (ped_mode << 2));
    p->rsv[1] = (uint8_t)cab_r;
    for (uint32_t j = 0; j < 3; j++) p->g[j] = (uint8_t)blk[B_NS].p[j];
}

static void mark_dirty(void) { preset_dirty = 1; draw_preset(); }

static void preset_send_all(void) {
    ped_sync();                                                     /* zuerst: sonst waere der neue Patch kurz zu laut */
    send_frame(0xFB, 0x87, ped_tgt);
    send_cab_r();
    send_type(B_AMP);
    for (uint32_t j = 0; j < 6; j++) send_par(B_AMP, j);
    send_type(B_CAB);
    send_type(B_NS);
    send_type(B_EQ);
    for (uint32_t j = 0; j < 3; j++) send_par(B_NS, j);
}

static void preset_select(uint32_t i) {
    cur_preset = i % N_PRESETS;
    preset_to_blk(&presets[cur_preset]);
    if (n_amp && blk[B_AMP].type >= n_amp) blk[B_AMP].type = 0;
    if (n_cab && blk[B_CAB].type >= n_cab) blk[B_CAB].type = 0;
    if (cab_r > n_cab) cab_r = 0;
    preset_dirty = 0;
    if (rt_ok) preset_send_all();
    draw_preset(); draw_amp(); draw_amp_params(); draw_gate(); draw_cab(); draw_status();
    leds_update();
}

static void show_msg(const char *m, uint16_t col) {
    msg_txt = m; msg_col = col;
    msg_until = g_ms + 2000u;
    if (!msg_until) msg_until = 1;
    draw_status();
}

static void preset_save_current(void) {
    blk_to_preset(&presets[cur_preset]);
    int r = presets_commit();
    if (r == 0) { preset_dirty = 0; show_msg("Preset saved", GREEN); }
    else show_msg(r == 1 ? "No flash for presets" : "Save failed", RED);
    draw_preset();
}

/* ---- RT-Befehle (FD-Rahmen) vom GD32 aus ---- */
static uint16_t crc16_ccitt(const uint8_t *p, uint32_t n) {
    uint16_t c = 0xFFFFu;
    while (n--) {
        c ^= (uint16_t)((uint16_t)*p++ << 8);
        for (int k = 0; k < 8; k++) {
            c = (c & 0x8000u) ? (uint16_t)((c << 1) ^ 0x1021u) : (uint16_t)(c << 1);
        }
    }
    return c;
}

/* Befehl cmd mit Nutzdaten an den RT; Antwort in rep (FD 8x len len status ...). 0 = keine/ungueltige Antwort */
static uint32_t rt_cmd(uint8_t cmd, const uint8_t *pl, uint32_t n, uint8_t *rep, uint32_t max) {
    uint8_t f[16];
    f[0] = 0xFD; f[1] = cmd; f[2] = (uint8_t)n; f[3] = 0;
    for (uint32_t i = 0; i < n; i++) f[4 + i] = pl[i];
    uint16_t c = crc16_ccitt(&f[1], 3 + n);
    f[4 + n] = (uint8_t)c; f[5 + n] = (uint8_t)(c >> 8);
    uint32_t r = rt_transact(f, 6 + n, rep, max, 400);
    if (r < 5 || rep[1] != (uint8_t)(0x80u | cmd) || rep[4] != 0) return 0;
    return r;
}

static void names_fetch(void) {
    static uint8_t rep[64];
    uint32_t r = rt_cmd(0x01, 0, 0, rep, sizeof rep);
    n_amp = n_cab = 0;
    if (r >= 21 && rep[18] == 0) {                       /* Paketstatus ok */
        uint32_t nm = rep[19], ni = rep[20];
        if (nm > MAX_PROF) nm = MAX_PROF;
        if (ni > MAX_PROF) ni = MAX_PROF;
        for (uint32_t k = 0; k < nm; k++) {
            uint8_t a[2] = {0, (uint8_t)k};
            if (rt_cmd(0x02, a, 2, rep, sizeof rep) >= 6) {
                for (uint32_t c = 0; c < 23; c++) nm_amp[k][c] = (char)rep[5 + c];
                nm_amp[k][23] = 0;
                n_amp = k + 1;
            }
        }
        for (uint32_t k = 0; k < ni; k++) {
            uint8_t a[2] = {1, (uint8_t)k};
            if (rt_cmd(0x02, a, 2, rep, sizeof rep) >= 6) {
                for (uint32_t c = 0; c < 23; c++) nm_cab[k][c] = (char)rep[5 + c];
                nm_cab[k][23] = 0;
                n_cab = k + 1;
            }
        }
    }
    if (blk[B_AMP].type >= n_amp) blk[B_AMP].type = 0;
    if (blk[B_CAB].type >= n_cab) blk[B_CAB].type = 0;
    send_type(B_AMP);
    send_type(B_CAB);
    draw_amp();
    draw_cab();
}

/* ---- SysEx ----
 * 01 PING -> 41 maj min
 * 02 STATUS -> 42 + 30 Datenbytes (je < 0x80): rt_ok in out flags amp_on amp_type cab_on cab_type ns_on n_amp n_cab
 *    master ped_mode ped_val_hi ped_val_lo, dann AMP p0..5 und NS p0..2 je (hi, lo)
 * 03 NAME kind idx -> 43 + ASCII (kind 0 Modell, 1 IR)
 * 10 SET blk par hi lo -> 50 status  (blk 2 AMP, 3 CAB, 4 NS; par 0 on, 1 typ, 2+j Parameter j)
 * 11 SYS id hi lo -> 51 status       (id 0 Pedal-Modus, 1 Kalibrierung zuruecksetzen)
 * 20 RT-Rahmen durchreichen -> 21 (oder 7F 20 bei Timeout) */
static void sx_reply(uint8_t cmd, const uint8_t *d, uint32_t n) {
    static uint8_t o[96];
    o[0] = 0xF0; o[1] = 0x7D; o[2] = 'O'; o[3] = 'G'; o[4] = cmd;
    for (uint32_t i = 0; i < n; i++) o[5 + i] = d[i] & 0x7Fu;
    o[5 + n] = 0xF7;
    usb_sysex_send(o, (int)(6 + n));
}

/* ---- GD32-Selbstupdate ueber SysEx ----
 * Das neue App-Image (ab 0x08004000) wird zuerst in einen Zwischenspeicher im Flash (0x08040000..) geschrieben,
 * dort per CRC32 geprueft und erst dann von einer Routine im RAM auf 0x08004000 kopiert. Bootloader (0x08000000..0x08003FFF)
 * und Ausleseschutz bleiben unberuehrt; bei Stromausfall waehrend des Kopierens bleibt der Update-Modus als Rettung.
 *   30 FWINFO                    -> 70 + enc7{status, proto, stage_base u32, max_len u32, major, minor}
 *   34 FWERASE enc7{len u32}     -> 74 status   (Zwischenspeicher fuer len Byte loeschen)
 *   31 FWDATA enc7{off u32, data <=256 B} -> 71 status   (wiederholbar: gleiche Daten schreiben ist ok)
 *   32 FWCRC  enc7{len u32}      -> 72 + enc7{status, crc32 u32}
 *   33 FWINSTALL enc7{len u32, crc32 u32} -> 73 status; bei 0 startet die Installation, das Geraet startet neu.
 * status: 0 ok, 1 kein Zwischenspeicher/ungueltige Angabe, 2 Flashfehler, 3 Laenge, 4 CRC, 5 Vektortabelle */
#define FW_APP    0x08004000u
#define FW_STAGE  0x08040000u
static uint32_t fw_max(void) {                                      /* 0 = kein Platz fuer den Zwischenspeicher */
    if (!store_base || store_base < FW_STAGE + 0x10000u) return 0;
    uint32_t m = store_base - FW_STAGE;
    return m > FW_STAGE - FW_APP ? FW_STAGE - FW_APP : m;
}
__attribute__((section(".ramfunc"), noinline, noreturn))
static void fw_install_ram(uint32_t len) {                          /* laeuft aus dem RAM: der App-Flash wird ueberschrieben */
    __asm volatile("cpsid i" ::: "memory");
    const uint32_t n = (len + 1u) & ~1u;
    for (uint32_t attempt = 0; attempt < 3u; attempt++) {
        if (FMC_CR & 0x80u) { FMC_KEYR = 0x45670123u; FMC_KEYR = 0xCDEF89ABu; }
        for (uint32_t a = 0; a < n; a += PAGE_SZ) {
            FMC_CR = 2u; FMC_AR = FW_APP + a; FMC_CR = 2u | 0x40u;
            while (FMC_SR & 1u) { }
            FMC_SR = 0x34u;
        }
        FMC_CR = 1u;
        for (uint32_t i = 0; i < n; i += 2) {
            *(volatile uint16_t *)(FW_APP + i) = *(volatile uint16_t *)(FW_STAGE + i);
            while (FMC_SR & 1u) { }
            FMC_SR = 0x34u;
        }
        FMC_CR = 0x80u;
        uint32_t ok = 1;
        for (uint32_t i = 0; i < n; i += 2)
            if (*(volatile uint16_t *)(FW_APP + i) != *(volatile uint16_t *)(FW_STAGE + i)) { ok = 0; break; }
        if (ok) break;
    }
    REG32(0xE000ED0Cu) = 0x05FA0004u;                              /* SCB->AIRCR: System-Reset */
    for (;;) { }
}
static uint8_t fw_vectors_ok(uint32_t len) {
    const volatile uint32_t *v = (const volatile uint32_t *)FW_STAGE;
    if (v[0] < 0x20000000u || v[0] > 0x20010000u) return 0;
    for (uint32_t k = 1; k <= 3; k++) {                             /* Reset, NMI, HardFault: Thumb-Adresse im Image */
        if (!(v[k] & 1u) || (v[k] & ~1u) < FW_APP || (v[k] & ~1u) >= FW_APP + len) return 0;
    }
    return 1;
}
static void fw_reply(uint8_t cmd, uint8_t st, const uint8_t *x, uint32_t xn) {
    uint8_t raw[8], enc[16]; raw[0] = st;
    for (uint32_t i = 0; i < xn; i++) raw[1 + i] = x[i];
    sx_reply(cmd, enc, enc7(raw, 1 + xn, enc));
}
static void fw_cmd(uint8_t cmd, const uint8_t *r, uint32_t rl) {
    const uint32_t mx = fw_max();
    const uint32_t a = rl >= 4 ? (uint32_t)r[0] | ((uint32_t)r[1] << 8) | ((uint32_t)r[2] << 16) | ((uint32_t)r[3] << 24) : 0;
    const uint32_t b = rl >= 8 ? (uint32_t)r[4] | ((uint32_t)r[5] << 8) | ((uint32_t)r[6] << 16) | ((uint32_t)r[7] << 24) : 0;
    if (cmd == 0x30) {
        uint8_t raw[12], enc[16], o[24]; uint32_t k = 0;
        raw[k++] = mx ? 0 : 1; raw[k++] = 1;
        for (uint32_t i = 0; i < 4; i++) raw[k++] = (uint8_t)(FW_STAGE >> (8 * i));
        for (uint32_t i = 0; i < 4; i++) raw[k++] = (uint8_t)(mx >> (8 * i));
        raw[k++] = FW_VMAJOR; raw[k++] = FW_VMINOR;
        (void)enc;
        const uint32_t en = enc7(raw, k, o);
        sx_reply(0x70, o, en);
    } else if (cmd == 0x31) {                                       /* off + Daten */
        const uint32_t dl = rl >= 4 ? rl - 4u : 0;
        uint8_t st = 0;
        if (!mx || dl == 0 || dl > 256u || (dl & 1u) || (a & 1u) || a + dl > mx) st = 1;
        else {
            const uint8_t *d = r + 4;
            uint32_t same = 1;
            for (uint32_t i = 0; i < dl; i += 2)
                if (*(volatile uint16_t *)(FW_STAGE + a + i) != (uint16_t)(d[i] | (d[i + 1] << 8))) { same = 0; break; }
            if (!same) {
                uint32_t blank = 1;
                for (uint32_t i = 0; i < dl; i += 2) if (*(volatile uint16_t *)(FW_STAGE + a + i) != 0xFFFFu) { blank = 0; break; }
                if (!blank || fl_prog(FW_STAGE + a, d, dl)) st = 2;   /* nicht geloescht und anders: Fehler (vorher FWERASE) */
            }
        }
        sx_reply(0x71, &st, 1);
    } else if (cmd == 0x34) {                                       /* Zwischenspeicher fuer len Byte loeschen */
        uint8_t st = 0;
        if (!mx || a == 0 || a > mx) st = 3;
        else for (uint32_t o = 0; o < a && !st; o += PAGE_SZ) {
            uint32_t blank = 1;
            for (uint32_t i = 0; i < PAGE_SZ; i += 4) if (*(volatile uint32_t *)(FW_STAGE + o + i) != 0xFFFFFFFFu) { blank = 0; break; }
            if (!blank && fl_erase(FW_STAGE + o)) st = 2;
        }
        sx_reply(0x74, &st, 1);
    } else if (cmd == 0x32) {                                       /* CRC ueber len Byte */
        if (!mx || a == 0 || a > mx) { fw_reply(0x72, 3, 0, 0); return; }
        const uint32_t c = crc32_buf((const uint8_t *)FW_STAGE, a);
        uint8_t x[4] = { (uint8_t)c, (uint8_t)(c >> 8), (uint8_t)(c >> 16), (uint8_t)(c >> 24) };
        fw_reply(0x72, 0, x, 4);
    } else if (cmd == 0x33) {                                       /* len + crc32 */
        uint8_t st = 0;
        if (!mx) st = 1;
        else if (a < 0x100u || a > mx) st = 3;
        else if (crc32_buf((const uint8_t *)FW_STAGE, a) != b) st = 4;
        else if (!fw_vectors_ok(a)) st = 5;
        sx_reply(0x73, &st, 1);
        if (st) return;
        delay_ms(100);                                              /* Antwort noch abschicken */
        fill_rect(0, 0, 320, 240, BLACK);
        text_px(16, 100, "Installing firmware", WHITE, BLACK, 2, 19);
        text_px(16, 140, "Do not switch off", GREY, BLACK, 1, 17);
        delay_ms(50);
        fw_install_ram(a);
    }
}

static void sx_status(void) {
    uint8_t d[48], *q = d;
    *q++ = (uint8_t)rt_ok; *q++ = m_in; *q++ = m_out; *q++ = m_fl;
    *q++ = blk[B_AMP].on; *q++ = blk[B_AMP].type; *q++ = blk[B_CAB].on; *q++ = blk[B_CAB].type; *q++ = blk[B_NS].on;
    *q++ = (uint8_t)n_amp; *q++ = (uint8_t)n_cab; *q++ = (uint8_t)master_val; *q++ = (uint8_t)ped_mode;
    *q++ = (uint8_t)(ped_val >> 7); *q++ = (uint8_t)(ped_val & 0x7F);
    for (uint32_t j = 0; j < 6; j++) { *q++ = (uint8_t)(blk[B_AMP].p[j] >> 7); *q++ = (uint8_t)(blk[B_AMP].p[j] & 0x7F); }
    for (uint32_t j = 0; j < 3; j++) { *q++ = (uint8_t)(blk[B_NS].p[j] >> 7); *q++ = (uint8_t)(blk[B_NS].p[j] & 0x7F); }
    *q++ = (uint8_t)cur_preset; *q++ = (uint8_t)preset_dirty; *q++ = (uint8_t)midi_ch;
    *q++ = (uint8_t)((rx_e5 >> 7) & 0x7F); *q++ = (uint8_t)(rx_e5 & 0x7F); *q++ = (uint8_t)(rx_bytes & 0x7F); *q++ = (uint8_t)(rx_fe + rx_ne + rx_ore) & 0x7F; *q++ = (uint8_t)(rx_rehs & 0x7F);
    sx_reply(0x42, d, (uint32_t)(q - d));
}

static uint8_t sx_set(uint32_t b, uint32_t par, uint32_t v) {
    if (b != B_AMP && b != B_CAB && b != B_NS && b != B_EQ) return 1;
    if (b == B_EQ && par != 0) return 3;                    /* EQ: nur Ein/Aus */
    if (par == 0) {
        blk[b].on = v ? 1 : 0;
        if (b == B_CAB) cab_sync();
        send_type(b);
    } else if (par == 1) {
        uint32_t lim = b == B_AMP ? n_amp : (b == B_CAB ? n_cab : 1);
        if (v >= lim) return 2;
        blk[b].type = (uint8_t)v;
        send_type(b);
    } else {
        uint32_t j = par - 2, cnt = b == B_AMP ? 6 : (b == B_NS ? 3 : 0);
        if (j >= cnt) return 3;
        blk[b].p[j] = (uint16_t)(v > 100 ? 100 : v);
        send_par(b, j);
    }
    if (b == B_AMP) { draw_amp(); draw_amp_params(); }
    else if (b == B_CAB) draw_cab();
    else if (b == B_EQ) draw_amp_params();
    else { draw_gate(); }
    leds_update();
    mark_dirty();
    return 0;
}

static void ped_reset(void) { ped_min = 4095; ped_max = 0; }

/* ---- USB-MIDI Program/Control Change ----
 * Senden: Preset-Wechsel per Fusstaster -> PC; Regler (Encoder) und Vol-Poti -> CC.
 * Empfangen: PC 0..31 waehlt das Preset; CC 20..24 Gain/Gate/Bass/Mid/Treble, 25 Gate, 26 EQ, 27 NAM, 28 Cab (>= 64 = an),
 *            29 Modell, 30 IR. Kanal = midi_ch (Omni = alle). */
static uint8_t midi_tx_ch(void) { return midi_ch < 16 ? (uint8_t)midi_ch : 0; }
static void midi_pc_out(void) { if (!(set_flags & SF_NO_SEND)) usb_midi_send((uint8_t)(0xC0u | midi_tx_ch()), (uint8_t)cur_preset, 0); }
static void midi_cc_out(uint32_t knob, uint32_t v) {
    if (!(set_flags & SF_NO_CC) && knob < 6) usb_midi_send((uint8_t)(0xB0u | midi_tx_ch()), (uint8_t)(knob == 5 ? 31u : 20u + knob), (uint8_t)(v * 127u / 100u));
}
static void midi_poll(void) {
    uint8_t m[3];
    while (usb_midi_get(m)) {
        if (midi_ch < 16 && (uint32_t)(m[0] & 15u) != midi_ch) continue;
        if (brw || ned) continue;
        const uint8_t type = m[0] & 0xF0u;
        if (type == 0xC0 && !(set_flags & SF_NO_RECV)) {
            if (m[1] < N_PRESETS) preset_select(m[1]);
        } else if (type == 0xB0 && !(set_flags & SF_NO_CC)) {
            const uint32_t c = m[1], v = m[2];
            if ((c >= 20 && c <= 24) || c == 31) {                  /* 31 = Patch-Pegel */
                const uint32_t k = c == 31 ? 5u : c - 20, par = knob_par[k];
                *par_ptr(par) = (uint16_t)(v * 100u / 127u);
                par_send(par); draw_knob_val(k); mark_dirty();
            } else if (c >= 25 && c <= 28) {
                const uint32_t bi = c == 25 ? B_NS : (c == 26 ? B_EQ : (c == 27 ? B_AMP : B_CAB));
                blk[bi].on = v >= 64u ? 1 : 0;
                if (bi == B_CAB) cab_sync();
                send_type(bi); draw_amp(); draw_cab(); draw_amp_params(); leds_update(); mark_dirty();
            } else if ((c == 29 && n_amp) || (c == 30 && n_cab)) {
                const uint32_t bi = c == 29 ? B_AMP : B_CAB, n = c == 29 ? n_amp : n_cab;
                blk[bi].type = (uint8_t)(v % n);
                send_type(bi); draw_amp(); draw_cab(); mark_dirty();
            }
        }
    }
}
static void ped_set_mode(uint32_t m) {
    ped_mode = m ? 1u : 0u;                                         /* die Kalibrierung bleibt erhalten */
    ped_sync();
    draw_status();
}


/* Einstellungen lesen/setzen (Editor):
 *   16 SGET -> 56 + 13 Bytes: eq_on cab_r ped_tgt flags midi_ch ped_mode view n_cab tun_hz_hi tun_hz_lo tun_conf tun_fresh in_trim+20
 *        flags: 1 MIDI send PC AUS, 2 receive PC AUS, 4 CC AUS, 8 Cab-Sim AUS, 16 Grossanzeige; view: 0 normal, 1 Debug, 2 Tuner
 *   17 SSET id hi lo -> 57 status (0 ok, 1 ungueltig/nicht moeglich)
 *        id 0 EQ an, 1 CAB R (0 = wie links, 1..n_cab), 2 Pedal-Ziel (0 Ausgang, 1 Eingang), 3 MIDI send PC, 4 MIDI receive PC, 5 MIDI CC,
 *        6 Cab-Sim global, 7 Grossanzeige, 8 MIDI-Kanal (0..15, 16 = Omni), 9 Tuner an/aus, 10 Einstellungen+Presets im Flash speichern,
 *        11 Eingangspegel (dB + 20, 0..40) */
static void sx_sget(void) {
    uint8_t d[16], *q = d;
    const uint32_t fresh = tun_ms && (uint32_t)(g_ms - tun_ms) < 600u && dbg == 2;
    *q++ = (uint8_t)blk[B_EQ].on; *q++ = (uint8_t)(cab_r & 0x7Fu); *q++ = (uint8_t)ped_tgt; *q++ = (uint8_t)(set_flags & 31u);
    *q++ = (uint8_t)midi_ch; *q++ = (uint8_t)ped_mode; *q++ = (uint8_t)(dbg == 2 ? 2 : (dbg ? 1 : 0)); *q++ = (uint8_t)n_cab;
    *q++ = fresh ? (uint8_t)((tun_hz10 >> 7) & 0x7Fu) : 0; *q++ = fresh ? (uint8_t)(tun_hz10 & 0x7Fu) : 0; *q++ = fresh ? (uint8_t)(tun_conf & 0x7Fu) : 0; *q++ = (uint8_t)fresh;
    *q++ = (uint8_t)(in_trim + IN_TRIM_MAX);
    sx_reply(0x56, d, (uint32_t)(q - d));
}
static uint8_t sx_sset(uint32_t id, uint32_t v) {
    switch (id) {
    case 0: return sx_set(B_EQ, 0, v ? 1u : 0u);
    case 1:
        if (v > n_cab) return 1;
        cab_r = v; send_cab_r(); draw_cab(); mark_dirty(); return 0;
    case 2: ped_tgt = v ? 1u : 0u; send_frame(0xFB, 0x87, ped_tgt); mark_dirty(); return 0;
    case 3: case 4: case 5: {
        const uint32_t bit = id == 3 ? SF_NO_SEND : (id == 4 ? SF_NO_RECV : SF_NO_CC);
        if (v) set_flags &= ~bit; else set_flags |= bit;
        set_changed = 1; return 0;
    }
    case 6: return sx_set(B_CAB, 0, v ? 1u : 0u);
    case 7:
        if (v) set_flags |= SF_BIG; else set_flags &= ~SF_BIG;
        set_changed = 1; edit_until = 0;
        if (!(dbg || stm || brw || ned)) draw_all();
        return 0;
    case 8: if (v > 16) return 1; midi_ch = v; set_changed = 1; return 0;
    case 9:
        if (v) { if (dbg == 2) return 0; if (dbg || stm || brw || ned) return 1; tun_open(); }
        else if (dbg == 2) tun_close();
        return 0;
    case 10: { int r = presets_commit(); if (!r) set_changed = 0; return r ? 1 : 0; }
    case 11: if (v > 2u * IN_TRIM_MAX) return 1; in_trim = (int32_t)v - IN_TRIM_MAX; send_in_trim(); set_changed = 1; if (stm) stm_draw(); return 0;
    default: return 1;
    }
}

static uint32_t sx_last_ms, sx_rt_ms;       /* letzter SysEx-Befehl; letzter durchgereichter RT-Rahmen (Upload) */
static void sysex_service(void) {
    static uint8_t in[400], raw[320], rep[320], out[400];
    int n = usb_sysex_get(in, sizeof in);
    if (n < 6 || in[0] != 0xF0 || in[1] != 0x7D || in[2] != 'O' || in[3] != 'G') {
        return;
    }
    sx_last_ms = g_ms;
    if (in[4] == 0x01) {
        static const uint8_t r[] = {0xF0, 0x7D, 'O', 'G', 0x41, FW_VMAJOR, FW_VMINOR, 0xF7}; /* GD32-Firmware-Version */
        usb_sysex_send(r, sizeof r);
    } else if (in[4] == 0x02) {
        sx_status();
    } else if (in[4] == 0x03 && n >= 8) {
        uint8_t d[24], k = 0;
        const char *s = in[5] == 0 ? (in[6] < n_amp ? nm_amp[in[6]] : "") : (in[6] < n_cab ? nm_cab[in[6]] : "");
        while (s[k] && k < 23) { d[k] = (uint8_t)s[k] & 0x7Fu; k++; }
        sx_reply(0x43, d, k);
    } else if (in[4] == 0x10 && n >= 10) {
        uint8_t st = sx_set(in[5], in[6], ((uint32_t)in[7] << 7) | in[8]);
        sx_reply(0x50, &st, 1);
    } else if (in[4] == 0x11 && n >= 9) {
        uint32_t v = ((uint32_t)in[6] << 7) | in[7];
        uint8_t st = 0;
        if (in[5] == 0) { ped_set_mode(v ? 1 : 0); mark_dirty(); } else if (in[5] == 1) ped_reset(); else st = 1;
        sx_reply(0x51, &st, 1);
    } else if (in[4] == 0x04 && n >= 7) {                       /* PGET idx -> 44 + 30 Bytes */
        uint8_t d[32], k = 0;
        if (in[5] < N_PRESETS) {
            const Preset *p = &presets[in[5]];
            for (uint32_t c = 0; c < 16; c++) d[k++] = (uint8_t)p->name[c] & 0x7Fu;
            d[k++] = p->amp_on; d[k++] = p->model; d[k++] = p->cab_on; d[k++] = p->ir; d[k++] = p->ns_on;
            for (uint32_t c = 0; c < 6; c++) d[k++] = p->a[c];
            for (uint32_t c = 0; c < 3; c++) d[k++] = p->g[c];
            d[k++] = p->rsv[0] & 7u; d[k++] = p->rsv[1] & 0x7Fu;                 /* bit0 EQ aus, bit1 Pedal-Ziel Eingang, bit2 Pedal an; CAB R */
        }
        sx_reply(0x44, d, k);
    } else if (in[4] == 0x12 && n >= 37) {                      /* PSET idx + 30 Bytes -> 52 status */
        uint8_t st = 1;
        if (in[5] < N_PRESETS) {
            Preset *p = &presets[in[5]];
            const uint8_t *s = &in[6];
            for (uint32_t c = 0; c < 16; c++) p->name[c] = (char)s[c];
            p->amp_on = s[16] & 1u; p->model = s[17]; p->cab_on = s[18] & 1u; p->ir = s[19]; p->ns_on = s[20] & 1u;
            for (uint32_t c = 0; c < 6; c++) p->a[c] = s[21 + c] > 100 ? 100 : s[21 + c];
            for (uint32_t c = 0; c < 3; c++) p->g[c] = s[27 + c] > 100 ? 100 : s[27 + c];
            if (n >= 39) { p->rsv[0] = s[30] & 7u; p->rsv[1] = s[31] & 0x7Fu; }     /* optional: EQ aus / Pedal-Ziel, CAB R */
            if (in[5] == cur_preset) preset_select(cur_preset);
            st = 0;
        }
        sx_reply(0x52, &st, 1);
    } else if (in[4] == 0x13 && n >= 7) {                       /* PSEL idx -> 53 status */
        uint8_t st = in[5] < N_PRESETS ? 0 : 1;
        if (!st) preset_select(in[5]);
        sx_reply(0x53, &st, 1);
    } else if (in[4] == 0x14) {                                 /* COMMIT -> 54 status */
        uint8_t st = (uint8_t)presets_commit();
        if (!st) { if (!preset_dirty) draw_preset(); show_msg("Presets saved", GREEN); }
        sx_reply(0x54, &st, 1);
    } else if (in[4] == 0x15 && n >= 7) {                       /* PCAP idx: aktuellen Zustand in Slot idx (ohne Flash) -> 55 */
        uint8_t st = in[5] < N_PRESETS ? 0 : 1;
        if (!st) { blk_to_preset(&presets[in[5]]); if (in[5] == cur_preset) { preset_dirty = 0; draw_preset(); } }
        sx_reply(0x55, &st, 1);
    } else if (in[4] == 0x16) {
        sx_sget();
    } else if (in[4] == 0x17 && n >= 9) {
        uint8_t st = sx_sset(in[5], ((uint32_t)in[6] << 7) | in[7]);
        sx_reply(0x57, &st, 1);
    } else if (in[4] >= 0x30 && in[4] <= 0x34 && in[n - 1] == 0xF7) {
        const uint32_t rl = dec7(&in[5], (uint32_t)n - 6u, raw);
        fw_cmd(in[4], raw, rl);
    } else if (in[4] == 0x20 && in[n - 1] == 0xF7) {
        uint32_t rl = dec7(&in[5], (uint32_t)n - 6u, raw);
        uint32_t al = rt_transact(raw, rl, rep, sizeof rep, 1500);
        sx_rt_ms = g_ms;
        if (rl >= 2 && (raw[1] == 0x13 || raw[1] == 0x11)) names_dirty = 1;       /* Paket geaendert -> Namen neu holen */
        out[0] = 0xF0; out[1] = 0x7D; out[2] = 'O'; out[3] = 'G';
        uint32_t o = 5;
        if (al) {
            out[4] = 0x21;
            o += enc7(rep, al, &out[5]);
        } else {
            out[4] = 0x7F;
            out[o++] = 0x20;
        }
        out[o++] = 0xF7;
        usb_sysex_send(out, (int)o);
    } else {
        uint8_t r[] = {0xF0, 0x7D, 'O', 'G', 0x7F, in[4], 0xF7}; /* unbekanntes Kommando */
        usb_sysex_send(r, sizeof r);
    }
}

static void draw_all(void) {
    fill_rect(0, 0, 320, 240, BLACK);
    big_force = 1;
    draw_preset();
    if (BIG_ON()) return;
    draw_amp_params();
    draw_amp();
    draw_cab();
    draw_status();
    meters_draw(1);
}

static void edit_touch(void) {                                      /* Bedienung in der Grossanzeige: Edit-Ansicht zeigen bzw. Zeit verlaengern */
    if (!(set_flags & SF_BIG) || dbg || stm || brw || ned) return;
    const uint32_t was = edit_until;
    edit_until = (g_ms + EDIT_MS) | 1u;
    if (!was) draw_all();
}
static void rx_poll(void) {
    static uint8_t win[4];
    while (rxr != rxw) {
        uint8_t b = rxbuf[rxr++ & (RXBUF - 1)];
        win[0] = win[1];
        win[1] = win[2];
        win[2] = win[3];
        win[3] = b;
        if (win[0] == 0xE5 && win[1] < 0x80 && win[2] < 0x80 && win[3] < 0x80) {   /* Pegelrahmen */
            m_in = win[1]; m_out = win[2]; m_fl = win[3]; m_ms = g_ms; rx_e5++;
        }
        if (win[0] == 0xE7 && win[1] < 0x80 && win[2] < 0x80 && win[3] < 0x80) { tun_hz10 = ((uint32_t)win[1] << 7) | win[2]; tun_conf = win[3]; tun_ms = g_ms | 1u; }   /* Tuner */
        if (win[0] == 0xE8 && win[1] < 0x80 && win[2] < 0x80 && win[3] == 0) {                        /* RT-Version */
            if (!rt_ver_ok || rt_vmaj != win[1] || rt_vmin != win[2]) { rt_vmaj = win[1]; rt_vmin = win[2]; rt_ver_ok = 1; if (stm) stm_draw(); }
        }
        if (win[0] == 0xE6 && win[1] < 0x80 && win[2] < 0x80 && win[3] == 0) m_load = win[1];   /* Rechenlast in % */
        if (win[0] == 0xAA && win[1] == 0xAA && win[2] == 0 && win[3] == 0) {
            rt_ok = 0; /* triggert (erneutes) Laden */
            hs_tries = 0xFFFFu;
            names_dirty = 1;
        }
    }
}

static const uint8_t mat_row_pin[2] = {7, 5};
static uint32_t last_dbg;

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
        Pin q = {GPIOC_BASE, 1};
        cfg_mode(&q, 0x0u); /* PC1 analog (Pedal, ungeprueft) */
    }

    presets_init();
    preset_to_blk(&presets[cur_preset]);
    lcd_init();
    fill_rect(0, 0, 320, 240, BLACK);                       /* ganzer Hintergrund im Monokai-Grau, auch hinter dem Text */
    /* Splashscreen: Wortmarke, solange der Rest startet */
    const uint32_t splash_t0 = g_ms;
    text_px(16, 80, "Open", GREEN, BLACK, 4, 4);
    text_px(144, 80, "GE150", WHITE, BLACK, 4, 5);
    rect(16, 150, 288, 2, GREEN);
    text_px(28, 164, "open firmware for the Mooer GE150", GREY, BLACK, 1, 33);
    { char vs[12], *vo = vs; *vo++ = 'v'; vo = apl(vo, FW_VMAJOR); *vo++ = '.'; vo = apl(vo, FW_VMINOR); *vo = 0; text_px(160 - 4 * slen(vs), 214, vs, GREY, BLACK, 1, slen(vs)); }
    adc_init();
    uart_init();
    leds_update();
    while ((uint32_t)(g_ms - splash_t0) < 1500u) { }
    fill_rect(0, 0, 320, 240, BLACK);
    draw_all();
    /* D+-Pull-up ist fest verdrahtet: Trennung erzwingen, indem PA12 (D+) kurz aktiv auf Low gezogen wird.
     * Sonst merkt der Host den Wechsel Bootloader -> App nicht und enumeriert nicht neu. */
    GPIO_BRR(GPIOA_BASE) = 1u << 12;
    GPIO_CRH(GPIOA_BASE) = (GPIO_CRH(GPIOA_BASE) & ~(0xFu << 16)) | (0x2u << 16);   /* PA12 Ausgang PP 2 MHz, Low */
    delay_ms(60);
    GPIO_CRH(GPIOA_BASE) = (GPIO_CRH(GPIOA_BASE) & ~(0xFu << 16)) | (0x4u << 16);   /* PA12 wieder floating (USB) */
    usb_init();

    uint32_t last_hs = 0, last_adc = 0, last_usb = 0, last_meter = 0;
    uint8_t eb_u = 1, bo = 1, bu = 1, fl = 1, fr = 1, mrow[6] = {1, 1, 1, 1, 1, 1};
    (void)eb_u;

    while (1) {
        g_heartbeat++;
        rx_poll();
        sysex_service();
        if ((uint32_t)(g_ms - last_usb) >= 250u) {
            last_usb = g_ms;
            draw_usb();
        }

        /* Handshake */
        if (!rt_ok) {
            if (hs_tries == 0xFFFFu) {
                delay_ms(20);
                send_all();
                ped_sync();                                          /* send_all setzt das Pedal auf voll */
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

        /* Encoder oben: Wert des gewaehlten Felds (Modell, Cab-IR oder Regler); ganze Rasten seit dem letzten Durchlauf */
        const int32_t su = enc_take(&enc_u);
        if (su && dbg == 2) tun_close();
        if (su) edit_touch();
        if (su && ned) {
            ned_step((int)su);
        } else if (su && brw) {
            brw_step((int)su);
        } else if (su && stm) {
            stm_change((int)su, 0);
        } else if (su && !dbg) {
            if (sel_par == 8) {                                  /* rechte IR: 0 = wie links, 1..n = IR */
                const int32_t n = (int32_t)n_cab + 1;
                int32_t t = ((int32_t)cab_r + su) % n;
                if (t < 0) t += n;
                cab_r = (uint32_t)t;
                send_cab_r(); draw_cab(); mark_dirty();
            } else if (sel_par < 2) {
                const uint32_t cab = sel_par == 1, bi = cab ? B_CAB : B_AMP;
                const int32_t n = (int32_t)(cab ? n_cab : n_amp);
                if (n) {
                    int32_t t = ((int32_t)blk[bi].type + su) % n;
                    if (t < 0) t += n;
                    blk[bi].type = (uint8_t)t;
                    send_type(bi);
                    if (cab) draw_cab(); else draw_amp();
                    mark_dirty();
                }
            } else {
                const uint32_t k = sel_knob_par();
                const int32_t as = su < 0 ? -su : su, mult = as >= 4 ? 4 : (as >= 2 ? 2 : 1);   /* schnelles Drehen beschleunigt */
                int32_t v = (int32_t)*par_ptr(k) + su * mult;
                if (v < 0) v = 0;
                if (v > 100) v = 100;
                *par_ptr(k) = (uint16_t)v;
                par_send(k);
                draw_knob_val(sel_par - 2);
                mark_dirty();
                midi_cc_out(sel_par - 2, (uint32_t)v);
            }
        }
        /* Encoder unten: Feld waehlen (positiv = naechstes Feld) */
        const int32_t sl = enc_take(&enc_l);
        if (sl && dbg == 2) tun_close();
        if (sl) edit_touch();
        if (sl && ned) {
            ned_move((int)sl);
        } else if (sl && brw) {
            /* Browser: unterer Encoder macht nichts */
        } else if (sl && stm) {
            int32_t c = ((int32_t)stm_sel + sl) % N_SET;
            if (c < 0) c += N_SET;
            stm_sel = (uint32_t)c; stm_draw();
        } else if (sl && !dbg) {
            static const uint8_t sel_order[N_VP] = {0, 1, 8, 2, 3, 4, 5, 6, 7};   /* Modell, CAB L, CAB R, dann Gain..Treb, Patch */
            const uint32_t old = sel_par;
            int32_t pos = 0;
            for (int32_t i = 0; i < (int32_t)N_VP; i++) if (sel_order[i] == sel_par) pos = i;
            pos = (pos + sl) % (int32_t)N_VP;
            if (pos < 0) pos += N_VP;
            sel_par = sel_order[pos];
            draw_sel(old, 0);
            draw_sel(sel_par, 1);
        }
        /* Encoder-Taster oben: Browser oeffnen (Modelle, bei gewaehlter Cab-IR die IRs); im Browser: laden */
        uint8_t t1 = (uint8_t)rd(GPIOC_BASE, 3);
        if (t1 != bo) {
            bo = t1;
            if (!t1 && dbg == 2) {
                tun_close();
            } else if (!t1 && ned) {
                ned_close(1);
            } else if (!t1 && brw) {
                brw_close(1);
                if (mark_dirty_pending) { mark_dirty_pending = 0; mark_dirty(); }
            } else if (!t1 && stm) {
                stm_change(0, 1);
            } else if (!t1 && !dbg) {
                brw_open(sel_par == 8 ? 2u : (sel_par == 1 ? 1u : 0u));
            }
        }
        /* Encoder-Taster unten: Block des gewaehlten Felds an/aus (Modell/Regler: NAM, Gate: Gate, Cab-IR: Cab) */
        uint8_t t2 = (uint8_t)rd(GPIOC_BASE, 6);
        if (t2 != bu) {
            bu = t2;
            if (!t2 && dbg == 2) {
                tun_close();
            } else if (!t2 && ned) {
                ned_close(0);                                    /* unten klicken: Editor abbrechen */
            } else if (!t2 && brw) {
                brw_close(0);                                    /* unten klicken: Browser abbrechen */
            } else if (!t2 && stm) {
                stm_close();
            } else if (!t2 && !dbg && !stm && BIG_ON()) {
                edit_touch();                                    /* Grossanzeige: erster Klick zeigt nur die Edit-Ansicht */
            } else if (!t2 && !dbg && sel_par == 8) {
                cab_r = cab_r ? 0 : (uint32_t)blk[B_CAB].type + 1u;   /* rechts getrennt / wie links */
                send_cab_r(); draw_cab(); mark_dirty();
            } else if (!t2 && !dbg) {
                if (sel_par != 7) {                              /* Patch-Pegel hat keinen Schalter */
                    const uint32_t bi = sel_par == 3 ? B_NS : (sel_par >= 4 ? B_EQ : (sel_par == 1 ? B_CAB : B_AMP));   /* Gain/Modell: NAM, Gate: NS, Bass..Treble: EQ, IR: Cab */
                    blk[bi].on ^= 1u;
                    if (bi == B_CAB) cab_sync();
                    send_type(bi);
                    draw_amp(); draw_cab(); draw_amp_params();
                    leds_update();
                    mark_dirty();
                }
            }
        }
        /* Fusstaster: links Preset runter, rechts Preset hoch */
        uint8_t f1 = (uint8_t)rd(GPIOA_BASE, 8);
        static uint32_t fl_t0, fl_pend;                              /* linker Fusstaster: kurz = Preset runter (beim Loslassen), lang = Tuner */
        if (f1 != fl) {
            fl = f1;
            if (!f1) {                                               /* gedrueckt */
                if (dbg == 2) tun_close();
                else if (!brw && !ned && !stm && !dbg) { fl_t0 = g_ms; fl_pend = 1; }
            } else if (fl_pend) {                                    /* vor Ablauf losgelassen: kurzer Druck */
                fl_pend = 0;
                preset_select(cur_preset + N_PRESETS - 1u);
                midi_pc_out();
            }
        }
        if (fl_pend && !f1 && (uint32_t)(g_ms - fl_t0) >= 700u) {    /* lang gehalten: Tuner */
            fl_pend = 0;
            if (!(dbg || stm || brw || ned)) tun_open();
        }
        uint8_t f2 = (uint8_t)rd(GPIOB_BASE, 11);
        if (f2 != fr) {
            fr = f2;
            if (!f2 && dbg == 2) tun_close();
            else if (!f2 && !brw && !ned && !stm && !dbg) {
                preset_select(cur_preset + 1u);
                midi_pc_out();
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
        /* Spalten (Entprell-Kondensatoren!) erst wieder hoch warten, sonst erscheint z. B. TAP (Zeile 1) auch als SYSTEM (Zeile 2) */
        for (uint32_t w = 0; w < 10 && !(rd(GPIOD_BASE, 2) && rd(GPIOC_BASE, 4) && rd(GPIOC_BASE, 12)); w++) delay_ms(1);
        GPIO_BRR(GPIOC_BASE) = 1u << mat_row_pin[1];
        delay_ms(2);
        now[3] = (uint8_t)rd(GPIOD_BASE, 2);
        now[4] = (uint8_t)rd(GPIOC_BASE, 4);
        now[5] = (uint8_t)rd(GPIOC_BASE, 12);
        GPIO_BSRR(GPIOC_BASE) = 1u << mat_row_pin[1];
        static uint8_t last_now[6] = {1, 1, 1, 1, 1, 1};
        uint8_t cur[6];                                              /* Taste gilt erst, wenn zwei Scans in Folge gleich sind */
        for (uint32_t i = 0; i < 6; i++) { cur[i] = (now[i] == last_now[i]) ? now[i] : mrow[i]; last_now[i] = now[i]; }
        for (uint32_t i = 0; i < 6; i++) if (!now[i]) mat_busy_until = g_ms + 200u;
        for (uint32_t i = 0; i < 6; i++) {
            if (cur[i] != mrow[i]) {
                mrow[i] = cur[i];
                if (ned) {
                    if (!cur[i] && i == 0) ned_close(1);             /* SAVE: speichern */
                } else if (brw) {
                    /* im Browser keine Wirkung */
                } else if (!cur[i] && i == 5) {
                    sys_press();                             /* SYSTEM: Settings-Menue */
                } else if (dbg == 2) {
                    if (!cur[i]) tun_close();                /* Tuner: jede Taste beendet ihn */
                } else if (dbg || stm) {
                    /* in Menue und Debug-Ansicht sonst keine Wirkung */
                } else if (!cur[i] && (i == 1 || i == 2) && n_cab) {
                    edit_touch();
                    uint32_t t = blk[B_CAB].type;
                    t = (i == 2) ? (t + 1) % n_cab : (t + n_cab - 1) % n_cab;
                    blk[B_CAB].type = (uint8_t)t;
                    send_type(B_CAB);
                    draw_cab();
                    mark_dirty();
                } else if (!cur[i] && i == 0) {
                    ned_open();                              /* SAVE: Namen bearbeiten und speichern */
                } else if (!cur[i] && i == 3) {
                    edit_touch();
                    blk[B_NS].on ^= 1u;                      /* PLAY: Gate an/aus */
                    send_type(B_NS); draw_gate(); leds_update(); mark_dirty();
                } else if (!cur[i] && i == 4) {
                    edit_until = 0; set_flags ^= SF_BIG; set_changed = 1;    /* EXP: grosser Anzeigemodus (Zahl + Name) an/aus */
                    draw_all();
                }
            }
        }

        /* Master-Poti */
        if (rt_ok && g_ms - last_adc >= 40 && (int32_t)(g_ms - mat_busy_until) >= 0) {
            last_adc = g_ms;
            master_raw = adc_read(12);
            uint32_t v = master_raw * 100u / 4095u;
            uint32_t d = v > master_val ? v - master_val : master_val - v;
            if (d >= 2) {
                master_val = v;
                send_frame(0xFB, 0x82, v);
                draw_vol(); draw_vol_ovl(0);
                if (!(set_flags & SF_NO_CC) && midi_ch < 16) usb_midi_send((uint8_t)(0xB0u | midi_ch), 7, (uint8_t)(v * 127u / 100u));
                else if (!(set_flags & SF_NO_CC)) usb_midi_send(0xB0, 7, (uint8_t)(v * 127u / 100u));
            }
            /* Pedal (ADC-Kanal 11 = PC1, noch zu verifizieren): automatische Kalibrierung ueber min/max */
            ped_raw = adc_read(11);
            if (ped_mode) {
                /* erst ab 16 Schritten ausserhalb neu lernen: ADC-Rauschen an den Anschlaegen soll keinen Flash-Schreibzugriff ausloesen */
                if (ped_max < ped_min) { ped_min = ped_max = ped_raw; }
                else if (ped_raw + 16u < ped_min || ped_raw > ped_max + 16u) {
                    if (ped_raw < ped_min) ped_min = ped_raw; else ped_max = ped_raw;
                    ped_cal_ms = g_ms | 1u;
                }
                const uint32_t pv = ped_calc(), dd = pv > ped_val ? pv - ped_val : ped_val - pv;
                if (dd >= 24u || (pv != ped_val && (pv == 0 || pv == 4095u))) { ped_val = pv; send_frame(0xFB, 0x80, pv); draw_ped(0); draw_vol_ovl(1); }
            }
            if (ped_cal_ms && ped_max >= ped_min + PED_SPAN && (uint32_t)(g_ms - ped_cal_ms) > 3000u) { ped_cal_ms = 0; (void)store_write(1); }
        }
        if (msg_until && (int32_t)(g_ms - msg_until) > 0) { msg_until = 0; draw_status(); }
        if (ovl_until && (int32_t)(g_ms - ovl_until) > 0) { ovl_until = 0; if (BIG_ON() && !(dbg || stm || brw || ned)) rect(60, 222, 200, 16, BLACK); }
        if (edit_until) {                                            /* Edit-Ansicht: nach EDIT_MS ohne Bedienung zurueck zur Preset-Ansicht */
            if (dbg || stm || brw || ned) edit_until = (g_ms + EDIT_MS) | 1u;
            else if ((int32_t)(g_ms - edit_until) > 0) { edit_until = 0; draw_all(); }
        }
        midi_poll();
        if (dbg == 2) tun_service();
        if (dbg == 1 && (uint32_t)(g_ms - last_dbg) >= 500u) { last_dbg = g_ms; debug_draw(); }
        /* Pegelanzeige, hoechstens 10 Hz; ohne Rahmen vom RT (>1 s) Balken auf 0 */
        if (g_ms - last_meter >= 100u) {
            last_meter = g_ms;
            if (rt_ok && (uint32_t)(g_ms - m_ms) > 1000u) { m_in = m_out = 0; m_fl = 0; m_load = 255; }
            if (rt_ok && (uint32_t)(g_ms - m_ms) > 3000u && (uint32_t)(g_ms - sx_last_ms) > 3000u) {   /* RT still: neu verbinden */
                rt_ok = 0; hs_tries = 0; rx_rehs++; m_ms = g_ms;
                USART1_CR1 = (1u << 13) | (1u << 5) | (1u << 3) | (1u << 2);                          /* UART-Empfaenger sicher an */
            }
            meters_draw(0);
        }
        /* Namen aus dem Paket holen, wenn der RT bereit ist und kein Upload laeuft (die Statusabfragen des Editors alle 100 ms zaehlen nicht) */
        if (names_dirty && rt_ok && (uint32_t)(g_ms - sx_rt_ms) > 400u) {
            names_dirty = 0;
            names_fetch();
            draw_amp(); draw_cab(); draw_amp_params();
            draw_status();
        }
    }
}
