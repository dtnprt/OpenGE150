/* Bridge between the stock Mooer GD32 UI firmware and our DSP chain.
 *
 * Link: LPUART5 (GPIO_B1_12 TX / B1_13 RX) <-> GD32 USART1, 115200 8N1.
 * GD32 -> RT: 5-byte frames [block 0xE0..0xFB][param 0x80..][d2][d3][d4], value = (d2&3)<<14 | d3<<7 | d4
 *             bulk "FE EF type slot flag" + payload (type 2 = cab IR, 512 x 24 bit, 3 byte planes)
 * RT -> GD32: 4-byte frames; "AA AA 00 00" = DSP ready (handshake), "E0 84 00 00" = ack for E0 83
 *
 * Block mapping (from the stock RT firmware's parser; AMP/CAB assignment = best guess,
 * every frame is logged via RTT so it can be verified on the device):
 *   F3 = AMP  (81 on/type, 82 gain, 83 bass, 84 mid, 85 treble, 86 presence, 87 master)
 *   F4 = CAB  (81 on/type -> IR slot)
 */
#include <stdint.h>
#include <string.h>
#include "rt1052.h"
#include "bridge.h"
#include "chain.h"
#include "rtt.h"
#include "profiles.h"
#include "ota.h"
#include "tuner.h"
#include "version.h"
#include "qspi.h"

#define U5 0x40194000u
#define IRQ_LPUART5 24

#define BLK_AMP 0xF3
#define BLK_CAB 0xF4
#define BLK_EQ  0xF6                     /* EQ switch: 81 on/off (Bass/Mid/Treble/Presence bypassed when off) */
#define BLK_NS  0xF5                     /* Noise Gate: 81 on, 82 Schwelle, 83 Release, 84 Tiefe */
#define DWT_CYCCNT 0xE0001004u

static volatile uint8_t rx_ring[2048];
static volatile uint32_t rx_w, rx_r, rx_overrun;
static uint8_t frame[0x805 + 8];
static int fpos, fneed;
static int handshake_sent;

typedef struct { uint8_t on; uint16_t type; uint16_t p[12]; } blk_state_t;
static blk_state_t blk[16];                   /* index = block - 0xF0 */
static int cur_model = -1;                    /* aktives Modell aus dem Profilpaket */
static uint16_t glob[8];                      /* FB 80.. */
static float in_trim_db;                      /* FB 89: globaler Eingangspegel, Wert = dB + 20 */
volatile bridge_stats_t g_bridge;

void LPUART5_IRQHandler(void)
{
    uint32_t st = REG32(U5 + 0x14);
    if (st & (1u << 19)) rx_overrun++;
    if (st & 0x000F0000u) REG32(U5 + 0x14) = st & 0x000F0000u;              /* PF/FE/NF/OR (w1c); ein gesetztes OR blockiert sonst den Empfang */
    while (REG32(U5 + 0x14) & (1u << 21)) {                                    /* RDRF */
        uint8_t b = (uint8_t)REG32(U5 + 0x1C);
        if ((rx_w - rx_r) < sizeof rx_ring) { rx_ring[rx_w & (sizeof rx_ring - 1)] = b; rx_w++; }
        else rx_overrun++;
    }
}

static void tx(const uint8_t *b, int n)
{
    for (int i = 0; i < n; i++) {
        while (!(REG32(U5 + 0x14) & (1u << 23))) { }
        REG32(U5 + 0x1C) = b[i];
    }
}

static void send4(uint8_t a, uint8_t b, uint8_t c, uint8_t d)
{
    uint8_t f[4] = { a, b, c, d };
    tx(f, 4);
    rtt_printf("TX %02x %02x %02x %02x\n", a, b, c, d);
}

/* Profilpaket aus dem Flash lesen: IRs in die Slots, erstes Modell aktiv (auch nach einem Upload aufrufbar) */
void bridge_reload_profiles(void)
{
    int r = profiles_init();
    rtt_printf("profiles: %s (%d)  %d Modelle, %d IRs\n", r == 0 ? "ok" : "KEIN PAKET", r, profiles_model_count(), profiles_ir_count());
    for (int i = 0; i < profiles_ir_count(); i++) {
        int n; const float *t = profiles_ir_taps(i, &n);
        if (t) chain_load_ir48(i, t, n);
    }
    cur_model = -1;
    if (profiles_model_count()) {
        int m = blk[BLK_AMP - 0xF0].type % profiles_model_count();
        cur_model = m;
        if (profiles_model_weights(m)) chain_set_model(profiles_model_weights(m), profiles_model_trim_db(m));
        else chain_clear_model();              /* Modell passt nicht zu A2-Lite */
    } else {
        chain_clear_model();                   /* kein Paket / keine Modelle: Bypass */
    }
}

void bridge_init(void)
{
    /* LPUART5 already muxed + clocked by main (uart_init); make sure RX + RX IRQ are on */
    REG32(U5 + 0x18) &= ~((1u << 18) | (1u << 19));
    REG32(U5 + 0x28) |= (1u << 3) | (1u << 14);                 /* RXFE: 8-Byte-Empfangs-FIFO (Ueberlaeufe bei langen ISRs), RXFLUSH */
    REG32(U5 + 0x14) = 0x000F0000u;
    REG32(U5 + 0x18) |= (1u << 18) | (1u << 19) | (1u << 21) | (1u << 27);   /* RE, TE, RIE, ORIE */
    REG8(NVIC_IPR(IRQ_LPUART5)) = 0x40;
    REG32(NVIC_ISER(IRQ_LPUART5 / 32)) = 1u << (IRQ_LPUART5 % 32);
    memset(blk, 0, sizeof blk);
    bridge_reload_profiles();
    /* neutral defaults until the GD32 sends real values: amp on, knobs centred, master full */
    blk[BLK_AMP - 0xF0].on = 1;
    for (int i = 2; i <= 6; i++) blk[BLK_AMP - 0xF0].p[i] = 50;
    blk[BLK_AMP - 0xF0].p[7] = 100;
    blk[BLK_EQ - 0xF0].on = 1;
    glob[0] = 4095; glob[2] = 100;          /* Pedal und MASTER-Poti voll, bis der GD32 Werte schickt */
    fpos = 0; fneed = 5;
    send4(0xAA, 0xAA, 0x00, 0x00);          /* "DSP ready" like the stock firmware after boot */
    handshake_sent = 1;
}

/* map 0..100 UI values; anything above 100 is clamped */
static float k(uint16_t v) { return (v > 100 ? 100 : v) * 0.01f; }

static void apply(void)
{
    chain_params_t p; chain_get_params(&p);
    const blk_state_t *a = &blk[BLK_AMP - 0xF0], *c = &blk[BLK_CAB - 0xF0];
    p.amp_on      = a->on;
    p.model_slot  = a->type;
    p.in_trim_db  = in_trim_db;
    p.in_gain_db  = (k(a->p[2]) - 0.5f) * 40.0f;     /* gain   -20 .. +20 dB */
    p.bass_db     = (k(a->p[3]) - 0.5f) * 24.0f;     /* bass   -12 .. +12 dB */
    p.mid_db      = (k(a->p[4]) - 0.5f) * 24.0f;
    p.treble_db   = (k(a->p[5]) - 0.5f) * 24.0f;
    p.presence_db = (k(a->p[6]) - 0.5f) * 24.0f;
    /* Ausgangspegel = AMP-Master (-36..0 dB) + MASTER-Poti (FB 82, 0..100 -> -50..0 dB) + Pedal (FB 80, 12 Bit -> -40..0 dB) */
    float pedal = glob[0] > 4095 ? 4095.0f : (float)glob[0];
    const float ped_att = 40.0f * (1.0f - pedal / 4095.0f);          /* 0 .. -40 dB */
    const int ped_in = glob[7] == 1;                                 /* FB 87: 0 = Pedal wirkt auf den Ausgang, 1 = auf den Eingang */
    p.out_db      = -36.0f + k(a->p[7]) * 36.0f
                  - 50.0f * (1.0f - k(glob[2]))
                  - (ped_in ? 0.0f : ped_att);
    if (ped_in) p.in_gain_db -= ped_att;
    if (!blk[BLK_EQ - 0xF0].on) p.bass_db = p.mid_db = p.treble_db = p.presence_db = 0.0f;   /* EQ off: tone controls flat */
    p.cab_on      = c->on;
    p.ir_slot_r   = -1;
    const blk_state_t *n = &blk[BLK_NS - 0xF0];
    p.gate_on       = n->on;
    p.gate_thr_db   = -80.0f + 60.0f * k(n->p[2]);       /* -80 .. -20 dBFS */
    p.gate_rel_ms   = 20.0f + 480.0f * k(n->p[3]);       /* 20 .. 500 ms */
    p.gate_depth_db = 10.0f + 70.0f * k(n->p[4]);        /* 10 .. 80 dB */
    const int ni = profiles_ir_count();
    p.ir_slot     = ni ? c->type % ni : c->type % IR_SLOTS;
    if (c->p[11]) p.ir_slot_r = ni ? (c->p[11] - 1) % ni : (c->p[11] - 1) % IR_SLOTS;     /* CAB 8B: rechte IR + 1, 0 = wie links */
    if (profiles_model_count()) {                /* AMP-Typ waehlt das Modell */
        int m = a->type % profiles_model_count();
        if (m != cur_model) { cur_model = m; chain_set_model(profiles_model_weights(m), profiles_model_trim_db(m)); }
    }
    chain_set_params(&p);
}

static void handle_ir_upload(const uint8_t *f)
{
    int type = f[2], slot = f[3];
    if (type != 2 || slot >= IR_SLOTS) { rtt_printf("bulk type %d slot %d ignored\n", type, slot); return; }
    static float h[IR_LEN_MOOER];
    const uint8_t *d = f + 5;
    for (int i = 0; i < IR_LEN_MOOER; i++) {
        int32_t v = ((int32_t)d[i] << 16) | ((int32_t)d[0x200 + i] << 8) | d[0x400 + i];
        if (v & 0x800000) v |= (int32_t)0xFF000000;
        h[i] = (float)v * (1.0f / 8388608.0f);
    }
    chain_load_ir(slot, h, IR_LEN_MOOER);
    g_bridge.ir_uploads++;
    rtt_printf("IR slot %d uploaded (h[0..2] = %d %d %d)\n", slot, (int)(h[0] * 1e4f), (int)(h[1] * 1e4f), (int)(h[2] * 1e4f));
}

static void handle_frame(const uint8_t *f)
{
    const uint8_t b = f[0], prm = f[1];
    const uint16_t val = (uint16_t)(((f[2] & 3u) << 14) | ((uint16_t)f[3] << 7) | f[4]);
    g_bridge.frames++;
    rtt_printf("RX %02x %02x %02x %02x %02x  val=%u\n", b, prm, f[2], f[3], f[4], val);

    if (b == 0xE0 && prm == 0x83) { send4(0xE0, 0x84, 0x00, 0x00); return; }   /* SAI mode: ack only */
    if (b == 0xFB) {
        if (prm == 0x88) { tuner_set(val != 0); return; }                        /* FB 88: Stimmgeraet an/aus (Ausgang stumm) */
        if (prm == 0x89) { in_trim_db = (float)(val > 40 ? 40 : val) - 20.0f; apply(); return; }
        if (prm >= 0x80 && prm < 0x88) { glob[prm - 0x80] = val; if (prm == 0x80 || prm == 0x82 || prm == 0x87) apply(); }
        if (prm == 0x86) {
            tuner_set(0);                                            /* GD32 (neu) gestartet: Stimmgeraet sicher aus */                                       /* GD32 fragt nach "DSP ready": immer antworten (GD32 kann ohne RT-Reset neu starten), hoechstens alle 300 ms */
            static uint32_t last_ans;
            const uint32_t now = REG32(DWT_CYCCNT);
            if (!handshake_sent || (now - last_ans) > 180000000u) { send4(0xAA, 0xAA, 0x00, 0x00); last_ans = now; handshake_sent++; }
        }
        return;
    }
    if (b >= 0xF0 && b <= 0xFA) {
        blk_state_t *s = &blk[b - 0xF0];
        if (prm == 0x81) {
            /* Mooer: Wert = 0 -> Block aus, sonst Typ + 1 */
            s->on = val != 0;
            if (val) s->type = (uint16_t)(val - 1);
        } else if (prm >= 0x82 && prm < 0x80 + 12) {
            s->p[prm - 0x80] = val;
        }
        if (b == BLK_NS || b == BLK_EQ) apply();
        if (b == BLK_CAB && prm == 0x8B) apply();
        if (b == BLK_AMP || b == BLK_CAB) {
            apply();
            chain_params_t p; chain_get_params(&p);
            rtt_printf("  -> amp %s slot %d gain %d bass %d mid %d treb %d pres %d out %d | cab %s ir %d\n",
                       p.amp_on ? "on" : "off", p.model_slot, (int)p.in_gain_db, (int)p.bass_db, (int)p.mid_db,
                       (int)p.treble_db, (int)p.presence_db, (int)p.out_db, p.cab_on ? "on" : "off", p.ir_slot);
        }
    }
}

/* Pegelrahmen RT -> GD32: E5 in out flags (je 7 Bit; Pegel 0..127 = -60..0 dBFS; flags: 1 Gate offen, 2 Clip, 4 Modell, 8 Paket ok).
 * Alle 50 ms; nach Upload-Rahmen 300 ms Pause, damit sich Antworten nicht mit Pegelrahmen mischen. */
static uint32_t s_meter_t, s_ota_t;
static uint8_t db7(float db) { float v = (db + 60.0f) * (127.0f / 60.0f); return v < 0 ? 0 : v > 127 ? 127 : (uint8_t)v; }
static void meter_service(void)
{
    const uint32_t now = REG32(DWT_CYCCNT);
    if ((now - s_meter_t) < 30000000u || (now - s_ota_t) < 180000000u) return;
    s_meter_t = now;
    chain_meters_t m; chain_get_meters(&m);
    uint8_t fl = (m.gate_open ? 1 : 0) | (m.clip ? 2 : 0) | (chain_has_model() ? 4 : 0) | (profiles_model_count() ? 8 : 0);
    const uint8_t f[4] = { 0xE5, db7(m.in_db), db7(m.out_db), fl };
    tx(f, 4);                                  /* ohne RTT-Log (20 Hz wuerden den Puffer fuellen) */
    if (tuner_active()) {                      /* E7 hz_hi hz_lo conf: Tonhoehe in 0,1 Hz, alle ~100 ms (jeder 2. Pegelrahmen) */
        static uint8_t tc;
        if (++tc >= 2u) {
            tc = 0;
            unsigned hz10, conf; tuner_pitch(&hz10, &conf);
            const uint8_t t[4] = { 0xE7, (uint8_t)((hz10 >> 7) & 0x7F), (uint8_t)(hz10 & 0x7F), (uint8_t)(conf & 0x7F) };
            tx(t, 4);
        }
    }
    static uint8_t cnt;
    if (++cnt >= 10u) {                        /* Rechenlast alle ~0,5 s: E6 mittel max aux (je 7 Bit, % von 127 gekappt) */
        cnt = 0;
        uint8_t a, mx; uint16_t u, o; rt_load(&a, &mx, &u, &o);
        const uint8_t g[4] = { 0xE6, a > 127 ? 127 : a, mx > 127 ? 127 : mx, 0 };
        tx(g, 4);
        const uint8_t v[4] = { 0xE8, OG_RT_MAJOR, OG_RT_MINOR, 0 };          /* Firmware-Version des RT */
        tx(v, 4);
    }
}

/* call from the main loop */
void bridge_poll(void)
{
    meter_service();
    if (REG32(U5 + 0x14) & 0x000F0000u) {                      /* Fehlerflags nie stehen lassen (OR sperrt den Empfaenger) */
        if (REG32(U5 + 0x14) & (1u << 19)) rx_overrun++;
        REG32(U5 + 0x14) = 0x000F0000u;
    }
    static uint32_t last_b;
    if (fpos && (REG32(DWT_CYCCNT) - last_b) > 36000000u) fpos = 0;   /* halber Rahmen, 60 ms still: neu synchronisieren */
    while (rx_r != rx_w) {
        uint8_t c = rx_ring[rx_r & (sizeof rx_ring - 1)]; rx_r++;
        last_b = REG32(DWT_CYCCNT);
        if (fpos == 0) {                         /* hunt for a frame start */
            if (c < 0xE0) { g_bridge.junk++; continue; }
            fneed = 5;
        }
        frame[fpos++] = c;
        if (frame[0] == OTA_START) {                 /* Upload-Protokoll (siehe ota.h) */
            if (fpos == 4) {
                int t = ota_frame_total(frame);
                if (t < 0) { fpos = 0; g_bridge.junk++; continue; }
                fneed = t;
            }
            if (fpos >= 4 && fpos >= fneed) {
                static uint8_t rep[OTA_MAX_PAYLOAD + 16];
                s_ota_t = REG32(DWT_CYCCNT);
                int rl = ota_handle(frame, fpos, rep);
                s_ota_t = REG32(DWT_CYCCNT);
                if (rl > 0) tx(rep, rl);
                fpos = 0;
                const uint32_t il = ota_take_install();
                if (il) {                                /* Firmware-Update: Antwort ist raus, jetzt aus dem RAM installieren */
                    while (!(REG32(U5 + 0x14) & (1u << 22))) { }          /* TC: Antwort ist komplett gesendet */
                    for (uint32_t t0 = REG32(DWT_CYCCNT); (REG32(DWT_CYCCNT) - t0) < 60000000u;) { }   /* 100 ms */
                    qspi_install(QSPI_STAGE_START, il);
                }
            }
            continue;
        }
        if (fpos == 5 && frame[0] == 0xFE && frame[1] == 0xEF) {
            /* bulk: flag 0 -> header only; type 1 -> 0x800 payload; type 2 -> 0x600 payload */
            if (frame[4] == 0) { fpos = 0; continue; }
            fneed = 5 + (frame[2] == 1 ? 0x800 : 0x600);
        } else if (fpos == 2 && frame[0] != 0xFE && frame[1] < 0x80) {
            fpos = 0; g_bridge.junk++;           /* not a parameter frame: resync */
            continue;
        }
        if (fpos >= fneed) {
            if (frame[0] == 0xFE && frame[1] == 0xEF) handle_ir_upload(frame);
            else handle_frame(frame);
            fpos = 0;
        }
    }
    g_bridge.rx_overrun = rx_overrun;
}

/* test hook: feed bytes as if received */
void bridge_inject(const uint8_t *b, int n)
{
    for (int i = 0; i < n; i++) { rx_ring[rx_w & (sizeof rx_ring - 1)] = b[i]; rx_w++; }
}
