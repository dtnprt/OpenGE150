#include <stdint.h>
#include "gd32f103.h"
#include "usb.h"

/* ---- Register (STM32F103-kompatible USB-Peripherie @ 0x40005C00) ---- */
#define USB_BASE   0x40005C00u
#define USB_EPR(n) REG32(USB_BASE + 4u * (n))
#define USB_CNTR   REG32(USB_BASE + 0x40u)
#define USB_ISTR   REG32(USB_BASE + 0x44u)
#define USB_DADDR  REG32(USB_BASE + 0x4Cu)
#define USB_BTABLE REG32(USB_BASE + 0x50u)
#define PMA_BASE   0x40006000u

#define CNTR_FRES   (1u << 0)
#define CNTR_PDWN   (1u << 1)
#define CNTR_RESETM (1u << 10)
#define CNTR_CTRM   (1u << 15)
#define ISTR_RESET  (1u << 10)
#define ISTR_CTR    (1u << 15)

/* EPnR-Bits */
#define EP_CTR_RX   0x8000u
#define EP_SETUP    0x0800u
#define EP_CTR_TX   0x0080u
#define EP_T_BULK   0x0000u
#define EP_T_CTRL   0x0200u
#define STAT_RX     0x3000u
#define STAT_TX     0x0030u
#define RX_DIS 0x0000u
#define RX_STALL 0x1000u
#define RX_NAK 0x2000u
#define RX_VALID 0x3000u
#define TX_DIS 0x0000u
#define TX_STALL 0x0010u
#define TX_NAK 0x0020u
#define TX_VALID 0x0030u
#define EP_KEEP     0x070Fu   /* EA, TYPE, KIND */

usb_stats_t g_usb;

/* ---- Paketspeicher-Layout (lokale Byteadressen) ---- */
#define BT_ADDR_TX(n) (8u * (n) + 0u)
#define BT_CNT_TX(n)  (8u * (n) + 2u)
#define BT_ADDR_RX(n) (8u * (n) + 4u)
#define BT_CNT_RX(n)  (8u * (n) + 6u)
#define EP0_TX_OFF 0x40u
#define EP0_RX_OFF 0x80u
#define EP1_RX_OFF 0xC0u
#define EP1_TX_OFF 0x100u
#define EP_SIZE 64u

static inline volatile uint16_t *pma(uint32_t off) { return (volatile uint16_t *)(PMA_BASE + 2u * off); }

static void pma_write(uint32_t off, const uint8_t *src, uint32_t n)
{
    for (uint32_t i = 0; i < n; i += 2) {
        uint16_t w = src[i];
        if (i + 1 < n) w |= (uint16_t)src[i + 1] << 8;
        *pma(off + i) = w;
    }
}
static void pma_read(uint32_t off, uint8_t *dst, uint32_t n)
{
    for (uint32_t i = 0; i < n; i += 2) {
        uint16_t w = *pma(off + i);
        dst[i] = (uint8_t)w;
        if (i + 1 < n) dst[i + 1] = (uint8_t)(w >> 8);
    }
}

static void ep_rx(uint32_t n, uint16_t st) { uint16_t r = USB_EPR(n); USB_EPR(n) = (uint16_t)((r & EP_KEEP) | EP_CTR_RX | EP_CTR_TX | ((r ^ st) & STAT_RX)); }
static void ep_tx(uint32_t n, uint16_t st) { uint16_t r = USB_EPR(n); USB_EPR(n) = (uint16_t)((r & EP_KEEP) | EP_CTR_RX | EP_CTR_TX | ((r ^ st) & STAT_TX)); }
static void ep_clr_ctr_rx(uint32_t n) { uint16_t r = USB_EPR(n); USB_EPR(n) = (uint16_t)((r & EP_KEEP) | EP_CTR_TX); }
static void ep_clr_ctr_tx(uint32_t n) { uint16_t r = USB_EPR(n); USB_EPR(n) = (uint16_t)((r & EP_KEEP) | EP_CTR_RX); }
/* Daten-Toggle-Bits auf 0 bringen (DTOG_RX 0x4000, DTOG_TX 0x0040) */
static void ep_dtog_clear(uint32_t n)
{
    uint16_t r = USB_EPR(n);
    uint16_t v = (uint16_t)((r & EP_KEEP) | EP_CTR_RX | EP_CTR_TX);
    if (r & 0x4000u) v |= 0x4000u;
    if (r & 0x0040u) v |= 0x0040u;
    USB_EPR(n) = v;
}
static void set_rx_count_blocks(uint32_t n) { *pma(BT_CNT_RX(n)) = 0x8400u; }   /* 64 Byte: BL_SIZE=1, NUM_BLOCK=1 */

/* ---- Deskriptoren ---- */
static const uint8_t dev_desc[18] = {
    18, 1, 0x00, 0x02, 0, 0, 0, 64,
    0x09, 0x12, 0x01, 0x00,           /* VID 0x1209 (pid.codes), PID 0x0001 (Test) - nur Entwicklung */
    0x00, 0x01, 1, 2, 3, 1 };

#define CFG_TOTAL 101
static const uint8_t cfg_desc[CFG_TOTAL] = {
    9, 2, CFG_TOTAL, 0, 2, 1, 0, 0x80, 50,
    /* AudioControl */
    9, 4, 0, 0, 0, 1, 1, 0, 0,
    9, 0x24, 1, 0x00, 0x01, 9, 0, 1, 1,
    /* MIDIStreaming */
    9, 4, 1, 0, 2, 1, 3, 0, 0,
    7, 0x24, 1, 0x00, 0x01, 65, 0,
    6, 0x24, 2, 1, 1, 0,              /* IN-Jack embedded, id 1 */
    6, 0x24, 2, 2, 2, 0,              /* IN-Jack external, id 2 */
    9, 0x24, 3, 1, 3, 1, 2, 1, 0,     /* OUT-Jack embedded, id 3 <- jack 2 */
    9, 0x24, 3, 2, 4, 1, 1, 1, 0,     /* OUT-Jack external, id 4 <- jack 1 */
    9, 5, 0x01, 2, 64, 0, 0, 0, 0,    /* EP1 OUT bulk */
    5, 0x25, 1, 1, 1,
    9, 5, 0x81, 2, 64, 0, 0, 0, 0,    /* EP1 IN bulk */
    5, 0x25, 1, 1, 3,
};

static const uint8_t str_lang[4] = { 4, 3, 0x09, 0x04 };
static const char *const str_ascii[3] = { "OpenGE150", "OpenGE150 MIDI", "0001" };

/* ---- Steuerendpunkt (EP0) ---- */
static const uint8_t *ctl_ptr; static uint32_t ctl_len;      /* Rest der Antwort */
static uint8_t ctl_need_zlp, pending_addr, str_buf[64];
static uint8_t configured;

static void ep0_send_chunk(void)
{
    uint32_t n = ctl_len > EP_SIZE ? EP_SIZE : ctl_len;
    pma_write(EP0_TX_OFF, ctl_ptr, n);
    *pma(BT_CNT_TX(0)) = (uint16_t)n;
    ctl_ptr += n; ctl_len -= n;
    if (n < EP_SIZE) ctl_need_zlp = 0;
    ep_tx(0, TX_VALID);
}

static void ep0_reply(const uint8_t *p, uint32_t len, uint32_t wlen)
{
    if (len > wlen) len = wlen;
    ctl_ptr = p; ctl_len = len;
    ctl_need_zlp = (len < wlen && (len % EP_SIZE) == 0) ? 1 : 0;   /* kuerzere Antwort als angefragt, genau n*64 -> ZLP */
    if (len == 0) { *pma(BT_CNT_TX(0)) = 0; ctl_need_zlp = 0; ep_tx(0, TX_VALID); }
    else ep0_send_chunk();
    ep_rx(0, RX_VALID);                                           /* Status-Stufe (OUT, 0 Byte) */
}

static void ep0_status_in(void) { *pma(BT_CNT_TX(0)) = 0; ctl_len = 0; ctl_need_zlp = 0; ep_tx(0, TX_VALID); }
static void ep0_stall(void) { ep_tx(0, TX_STALL); ep_rx(0, RX_STALL); }

static void configure_eps(void)
{
    /* EP1: Bulk, OUT (RX) + IN (TX) */
    USB_EPR(1) = (uint16_t)(EP_T_BULK | 1u);
    *pma(BT_ADDR_RX(1)) = EP1_RX_OFF; set_rx_count_blocks(1);
    *pma(BT_ADDR_TX(1)) = EP1_TX_OFF; *pma(BT_CNT_TX(1)) = 0;
    ep_dtog_clear(1);
    ep_tx(1, TX_NAK);
    ep_rx(1, RX_VALID);
}

static void handle_setup(void)
{
    uint8_t s[8];
    pma_read(EP0_RX_OFF, s, 8);
    g_usb.setups++;
    const uint8_t bm = s[0], br = s[1];
    const uint16_t wval = (uint16_t)(s[2] | (s[3] << 8)), wlen = (uint16_t)(s[6] | (s[7] << 8));
    const uint8_t type = (bm >> 5) & 3;

    if (type == 0) {                                              /* Standard-Requests */
        switch (br) {
        case 6: {                                                 /* GET_DESCRIPTOR */
            const uint8_t dt = (uint8_t)(wval >> 8), di = (uint8_t)wval;
            if (dt == 1) { ep0_reply(dev_desc, sizeof dev_desc, wlen); return; }
            if (dt == 2) { ep0_reply(cfg_desc, CFG_TOTAL, wlen); return; }
            if (dt == 3) {
                if (di == 0) { ep0_reply(str_lang, 4, wlen); return; }
                if (di <= 3) {
                    const char *t = str_ascii[di - 1]; uint32_t n = 0;
                    while (t[n] && n < 30) n++;
                    str_buf[0] = (uint8_t)(2 + 2 * n); str_buf[1] = 3;
                    for (uint32_t i = 0; i < n; i++) { str_buf[2 + 2 * i] = (uint8_t)t[i]; str_buf[3 + 2 * i] = 0; }
                    ep0_reply(str_buf, 2 + 2 * n, wlen); return;
                }
            }
            ep0_stall(); return;
        }
        case 5: pending_addr = (uint8_t)(wval & 0x7F); ep0_status_in(); ep_rx(0, RX_VALID); return;   /* SET_ADDRESS */
        case 9: configured = (uint8_t)wval; if (configured) { configure_eps(); g_usb.configured++; } ep0_status_in(); ep_rx(0, RX_VALID); return;
        case 8: { static uint8_t c; c = configured; ep0_reply(&c, 1, wlen); return; }      /* GET_CONFIGURATION */
        case 0: { static const uint8_t z[2] = {0, 0}; ep0_reply(z, 2, wlen); return; }     /* GET_STATUS */
        case 11: ep0_status_in(); ep_rx(0, RX_VALID); return;                              /* SET_INTERFACE */
        case 10: { static const uint8_t z = 0; ep0_reply(&z, 1, wlen); return; }           /* GET_INTERFACE */
        case 1: case 3: ep0_status_in(); ep_rx(0, RX_VALID); return;                       /* CLEAR/SET_FEATURE */
        default: ep0_stall(); return;
        }
    }
    ep0_stall();
}

/* ---- MIDI / SysEx ---- */
#define SX_MAX 600
static uint8_t sx_buf[SX_MAX]; static volatile uint16_t sx_len; static volatile uint8_t sx_ready, sx_collect;
static uint8_t sx_out[SX_MAX]; static volatile uint16_t sx_out_len;     /* fertig zum Abholen */

static uint8_t mm_q[16][3]; static volatile uint8_t mm_w, mm_r;          /* Ring kurzer Nachrichten */
static void midi_rx_packet(const uint8_t *p)
{
    uint8_t cin = p[0] & 0x0F, n;
    if (cin == 0xB || cin == 0xC) {                                       /* Control Change / Program Change */
        uint8_t nw = (uint8_t)((mm_w + 1) & 15);
        if (nw != mm_r) { mm_q[mm_w][0] = p[1]; mm_q[mm_w][1] = p[2]; mm_q[mm_w][2] = cin == 0xB ? p[3] : 0; mm_w = nw; }
        return;
    }
    switch (cin) { case 0x4: n = 3; break; case 0x5: n = 1; break; case 0x6: n = 2; break; case 0x7: n = 3; break; default: return; }
    for (uint8_t i = 0; i < n; i++) {
        uint8_t b = p[1 + i];
        if (b == 0xF0) { sx_len = 0; sx_collect = 1; }
        if (!sx_collect) continue;
        if (sx_len < SX_MAX) sx_buf[sx_len++] = b; else { sx_collect = 0; g_usb.errors++; continue; }
        if (b == 0xF7) {
            sx_collect = 0;
            if (!sx_ready) { for (uint16_t k = 0; k < sx_len; k++) sx_out[k] = sx_buf[k]; sx_out_len = sx_len; sx_ready = 1; g_usb.sysex_rx++; }
            else g_usb.errors++;                                   /* Main hat das letzte noch nicht abgeholt */
        }
    }
}

static void ep1_rx_done(void)
{
    uint32_t cnt = *pma(BT_CNT_RX(1)) & 0x3FFu;
    uint8_t buf[64];
    if (cnt > 64) cnt = 64;
    pma_read(EP1_RX_OFF, buf, cnt);
    for (uint32_t i = 0; i + 4 <= cnt; i += 4) { midi_rx_packet(&buf[i]); g_usb.rx_packets++; }
    ep_clr_ctr_rx(1);
    ep_rx(1, RX_VALID);
}

int usb_midi_get(uint8_t msg[3])
{
    if (mm_r == mm_w) return 0;
    for (int i = 0; i < 3; i++) msg[i] = mm_q[mm_r][i];
    mm_r = (uint8_t)((mm_r + 1) & 15);
    return 1;
}

int usb_sysex_get(uint8_t *dst, int max)
{
    if (!sx_ready) return 0;
    int n = sx_out_len; if (n > max) n = max;
    for (int i = 0; i < n; i++) dst[i] = sx_out[i];
    sx_ready = 0;
    return n;
}

static int ep1_send(const uint8_t *pkt, uint32_t n)
{
    for (uint32_t t = 0; t < 2000000u; t++) {                      /* warten bis frei: STAT_TX != VALID */
        if ((USB_EPR(1) & STAT_TX) != TX_VALID) {
            pma_write(EP1_TX_OFF, pkt, n);
            *pma(BT_CNT_TX(1)) = (uint16_t)n;
            ep_tx(1, TX_VALID);
            g_usb.tx_packets++;
            return 0;
        }
    }
    g_usb.errors++;
    return -1;
}

int usb_sysex_send(const uint8_t *d, int len)
{
    uint8_t pkt[64]; uint32_t np = 0;
    int i = 0;
    while (i < len) {
        int rem = len - i;
        if (rem > 3) { pkt[np++] = 0x04; pkt[np++] = d[i]; pkt[np++] = d[i + 1]; pkt[np++] = d[i + 2]; i += 3; }
        else { pkt[np++] = (uint8_t)(0x04 + rem); pkt[np++] = d[i]; pkt[np++] = rem > 1 ? d[i + 1] : 0; pkt[np++] = rem > 2 ? d[i + 2] : 0; i += rem; }
        if (np == 64 || i >= len) { if (ep1_send(pkt, np)) return -1; np = 0; }
    }
    return 0;
}

void usb_midi_send(uint8_t status, uint8_t d1, uint8_t d2)
{
    if (!g_usb.configured) return;
    const uint8_t pkt[4] = { (uint8_t)(status >> 4), status, d1, d2 };
    const uint8_t n = 4;
    for (uint32_t t = 0; t < 30000u; t++) {                          /* kurz warten, sonst verwerfen (kein Host liest) */
        if ((USB_EPR(1) & STAT_TX) != TX_VALID) {
            pma_write(EP1_TX_OFF, pkt, n);
            *pma(BT_CNT_TX(1)) = n;
            ep_tx(1, TX_VALID);
            g_usb.tx_packets++;
            return;
        }
    }
}

/* ---- Init / ISR ---- */
void usb_init(void)
{
    RCC_APB1ENR |= (1u << 23);                 /* USBEN */
    REG32(0x40021010u) |= (1u << 23);          /* RCC_APB1RSTR: USB-Peripherie zuruecksetzen */
    REG32(0x40021010u) &= ~(1u << 23);
    USB_CNTR = CNTR_FRES;                      /* Power-up, Reset halten */
    for (volatile int i = 0; i < 1000; i++) { }
    USB_CNTR = 0;
    USB_ISTR = 0;
    USB_BTABLE = 0;
    USB_CNTR = CNTR_RESETM | CNTR_CTRM;
    NVIC_ISER0 = 1u << 20;                      /* IRQ 20 = USB_LP_CAN1_RX0 */
}

static void bus_reset(void)
{
    g_usb.resets++;
    configured = 0; pending_addr = 0; sx_collect = 0;
    *pma(BT_ADDR_TX(0)) = EP0_TX_OFF; *pma(BT_CNT_TX(0)) = 0;
    *pma(BT_ADDR_RX(0)) = EP0_RX_OFF; set_rx_count_blocks(0);
    USB_EPR(0) = (uint16_t)(EP_T_CTRL | 0u);
    ep_tx(0, TX_NAK);
    ep_rx(0, RX_VALID);
    USB_DADDR = 0x80u;                          /* EF, Adresse 0 */
}

void usb_isr(void)
{
    uint32_t istr;
    while (((istr = USB_ISTR) & (ISTR_CTR | ISTR_RESET)) != 0) {
        g_usb.last_istr = (uint16_t)istr;
        if (istr & ISTR_RESET) { USB_ISTR = ~ISTR_RESET; bus_reset(); continue; }
        const uint32_t ep = istr & 0xFu, dir_out = istr & 0x10u;
        if (ep == 0) {
            if (dir_out) {
                const uint16_t r = USB_EPR(0);
                if (r & EP_SETUP) { ep_clr_ctr_rx(0); handle_setup(); }
                else { ep_clr_ctr_rx(0); ep_rx(0, RX_VALID); }       /* Status-OUT */
            } else {
                ep_clr_ctr_tx(0);
                if (pending_addr) { USB_DADDR = 0x80u | pending_addr; pending_addr = 0; }
                if (ctl_len) ep0_send_chunk();
                else if (ctl_need_zlp) { ctl_need_zlp = 0; *pma(BT_CNT_TX(0)) = 0; ep_tx(0, TX_VALID); }
            }
        } else if (ep == 1) {
            if (dir_out) ep1_rx_done(); else ep_clr_ctr_tx(1);
        } else {                                 /* unbenutzter Endpunkt: Flag quittieren */
            uint16_t r = USB_EPR(ep);
            USB_EPR(ep) = (uint16_t)((r & EP_KEEP) | (dir_out ? EP_CTR_TX : EP_CTR_RX));
        }
    }
    USB_ISTR = ISTR_RESET;                      /* uebrige Flags (rc_w0) loeschen, ein neuer RESET bleibt erhalten */
}

void USB_LP_CAN1_RX0_IRQHandler(void) { usb_isr(); }
