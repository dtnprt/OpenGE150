/* Signal chain: input trim (global) -> meter/gate -> in gain -> NAM A2-Lite -> 4-band EQ -> cab IR (FIR) -> out level */
#include <string.h>
#include "chain.h"
#include "tuner.h"
#include "nam_a2lite.h"
#include "fir.h"

#define HOT __attribute__((section(".ramfunc")))
#define SR 48000.0f

typedef struct { float b0, b1, b2, a1, a2; } bq_coef_t;
typedef struct { float z1, z2; } bq_state_t;

static nam_a2l_t s_nam;
static bool s_have_model;                      /* audio-seitig: ein Modell ist geladen (sonst Bypass) */
static volatile bool s_model_clear;            /* Main -> Audio: Modell verwerfen */
static float s_cur_trim = 1.0f;
static fir_t s_fir, s_fir_r;
static float s_ir[IR_SLOTS][IR_LEN];
static uint8_t s_ir_valid[IR_SLOTS];

/* staging (main) -> active (audio) */
typedef struct {
    float in_trim, in_gain, out_gain;         /* in_trim: globaler Eingangspegel; in_gain: Trim * Gain des Presets */
    bool amp_on, cab_on;
    int ir_slot, ir_slot_r;                   /* ir_slot_r < 0: rechts = links */
    bq_coef_t eq[4];
    bool gate_on;
    float gate_thr, gate_floor, gate_rel;     /* linear; rel = Koeffizient je Sample */
} rt_params_t;
static rt_params_t s_stage, s_active;
static volatile uint32_t s_stage_seq, s_active_seq;
static volatile int s_fir_slot = -1, s_fir_slot_r = -1;          /* IR currently loaded in the FIR (audio side) */
static volatile uint32_t s_ir_dirty;           /* bit per slot: slot content changed */
static chain_params_t s_user;
static bq_state_t s_eq_state[4];

/* Noise Gate + Pegel (Audio-Kontext) */
static float s_gate_env, s_gate_g = 1.0f;
static int s_gate_hold;
static bool s_gate_open = true;
static volatile float s_pk_in, s_pk_out;
static volatile bool s_clip;

/* float-only math (no libm, no double): accurate to ~1e-6 for the ranges used here */
static float exp2_f(float x)
{
    if (x < -126.0f) return 0.0f;
    if (x > 127.0f) x = 127.0f;
    int i = (int)x; if ((float)i > x) i--;          /* floor */
    float f = x - (float)i, p;                      /* f in [0,1): 2^f minimax-ish polynomial */
    p = 1.0f + f * (0.693147182f + f * (0.240226507f + f * (0.0555041087f + f * (0.00961812911f
        + f * (0.00133335581f + f * 0.000154035304f)))));
    union { float f; int32_t i; } u = { .f = p }; u.i += i << 23; return u.f;
}
static float pow10_f(float x) { return exp2_f(x * 3.32192809f); }
static float sin_f(float x)                          /* |x| <= pi/2 */
{
    float x2 = x * x;
    return x * (1.0f - x2 / 6.0f * (1.0f - x2 / 20.0f * (1.0f - x2 / 42.0f * (1.0f - x2 / 72.0f))));
}
static float cos_f(float x) { return 1.0f - 2.0f * sin_f(0.5f * x) * sin_f(0.5f * x); }
static float db2lin(float db) { return pow10_f(db * 0.05f); }
static float log2_f(float x)                          /* x > 0, Fehler < 0,01 */
{
    union { float f; int32_t i; } u = { .f = x };
    float e = (float)((u.i >> 23) - 127);
    u.i = (u.i & 0x007FFFFF) | 0x3F800000;             /* Mantisse in [1,2) */
    float m = u.f;
    return e + (-0.34484843f * m + 2.02466578f) * m - 0.67487759f;
}
static float lin2db(float x) { return x < 1e-6f ? -120.0f : 6.02059991f * log2_f(x); }

/* RBJ cookbook */
static bq_coef_t bq_shelf(int high, float f0, float gain_db, float S)
{
    float A = pow10_f(gain_db / 40.0f), w0 = 2.0f * 3.14159265f * f0 / SR;
    float cw = cos_f(w0), sw = sin_f(w0);
    float alpha = sw / 2.0f * __builtin_sqrtf((A + 1.0f / A) * (1.0f / S - 1.0f) + 2.0f);
    float b0, b1, b2, a0, a1, a2, sa = 2.0f * __builtin_sqrtf(A) * alpha;
    if (!high) {
        b0 = A * ((A + 1) - (A - 1) * cw + sa); b1 = 2 * A * ((A - 1) - (A + 1) * cw);
        b2 = A * ((A + 1) - (A - 1) * cw - sa); a0 = (A + 1) + (A - 1) * cw + sa;
        a1 = -2 * ((A - 1) + (A + 1) * cw);     a2 = (A + 1) + (A - 1) * cw - sa;
    } else {
        b0 = A * ((A + 1) + (A - 1) * cw + sa); b1 = -2 * A * ((A - 1) + (A + 1) * cw);
        b2 = A * ((A + 1) + (A - 1) * cw - sa); a0 = (A + 1) - (A - 1) * cw + sa;
        a1 = 2 * ((A - 1) - (A + 1) * cw);      a2 = (A + 1) - (A - 1) * cw - sa;
    }
    return (bq_coef_t){ b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0 };
}
static bq_coef_t bq_peak(float f0, float gain_db, float Q)
{
    float A = pow10_f(gain_db / 40.0f), w0 = 2.0f * 3.14159265f * f0 / SR;
    float alpha = sin_f(w0) / (2.0f * Q), cw = cos_f(w0);
    float a0 = 1 + alpha / A;
    return (bq_coef_t){ (1 + alpha * A) / a0, -2 * cw / a0, (1 - alpha * A) / a0, -2 * cw / a0, (1 - alpha / A) / a0 };
}

void chain_init(void)
{
    s_have_model = false; s_model_clear = false;   /* die Firmware liefert kein Modell mit: ohne Paket Bypass */
    fir_init(&s_fir);
    memset(s_ir_valid, 0, sizeof s_ir_valid);
    memset(s_eq_state, 0, sizeof s_eq_state);
    /* default IR slot 0: unity impulse until something is uploaded */
    memset(s_ir, 0, sizeof s_ir);
    s_ir[0][0] = 1.0f; s_ir_valid[0] = 1;             /* slot 0 = neutral until the GD32 uploads IRs */
    fir_set_ir(&s_fir, s_ir[0], 1);
    s_fir_slot = -1; s_ir_dirty = 0;
    chain_params_t p = { .amp_on = true, .model_slot = 0, .in_gain_db = 0, .bass_db = 0, .mid_db = 0,
                         .treble_db = 0, .presence_db = 0, .cab_on = false, .ir_slot = 0, .out_db = -6.0f,
                         .gate_on = false, .gate_thr_db = -50.0f, .gate_rel_ms = 120.0f, .gate_depth_db = 50.0f };
    chain_set_params(&p);
    s_active = s_stage; s_active_seq = s_stage_seq;
}

void chain_get_params(chain_params_t *p) { *p = s_user; }
int chain_ir_valid(int slot) { return slot >= 0 && slot < IR_SLOTS && s_ir_valid[slot]; }

void chain_set_params(const chain_params_t *p)
{
    s_user = *p;
    rt_params_t r;
    r.in_trim = db2lin(p->in_trim_db);
    r.in_gain = db2lin(p->in_trim_db + p->in_gain_db);
    r.out_gain = db2lin(p->out_db);
    r.amp_on = p->amp_on;
    r.cab_on = p->cab_on && chain_ir_valid(p->ir_slot);
    r.ir_slot = p->ir_slot;
    r.ir_slot_r = chain_ir_valid(p->ir_slot_r) ? p->ir_slot_r : -1;
    r.gate_on = p->gate_on;
    r.gate_thr = db2lin(p->gate_thr_db);
    r.gate_floor = db2lin(-p->gate_depth_db);
    r.gate_rel = 1.0f / ((p->gate_rel_ms < 5.0f ? 5.0f : p->gate_rel_ms) * (SR * 0.001f));
    r.eq[0] = bq_shelf(0, 120.0f, p->bass_db, 0.7f);
    r.eq[1] = bq_peak(800.0f, p->mid_db, 0.7f);
    r.eq[2] = bq_shelf(1, 3200.0f, p->treble_db, 0.7f);
    r.eq[3] = bq_shelf(1, 6500.0f, p->presence_db, 0.7f);
    __asm__ volatile("cpsid i");
    s_stage = r; s_stage_seq++;
    __asm__ volatile("cpsie i");
}

/* sin(pi*x) for any x (float only) */
static float sinpi_f(float x)
{
    x -= 2.0f * (float)(int)(x * 0.5f);              /* -> (-2, 2) */
    if (x > 1.0f) x -= 2.0f; else if (x < -1.0f) x += 2.0f;   /* -> [-1, 1] */
    if (x > 0.5f) x = 1.0f - x; else if (x < -0.5f) x = -1.0f - x; /* -> [-0.5, 0.5] */
    return sin_f(x * 3.14159265f);
}

/* Resample an IR from src_rate to 48 kHz with a Blackman-windowed sinc (16 taps, main context only).
 * Gain is kept so the cab level matches the original. */
static int resample_to_48k(const float *h, int len, float src_rate, float *dst, int max)
{
    const float ratio = src_rate / SR;               /* input samples per output sample */
    int n = (int)((float)len / ratio) + 1; if (n > max) n = max;
    const float fc = ratio < 1.0f ? 1.0f : 1.0f / ratio;   /* upsampling: full band */
    for (int i = 0; i < n; i++) {
        float pos = (float)i * ratio, acc = 0.0f;
        int c = (int)pos;
        for (int k = c - 7; k <= c + 8; k++) {
            if (k < 0 || k >= len) continue;
            float d = pos - (float)k, s = (d == 0.0f) ? 1.0f : sinpi_f(fc * d) / (3.14159265f * fc * d);
            float wpos = (d + 8.0f) / 16.0f;                 /* 0..1 window */
            /* Blackman via sinpi: cos(2*pi*t) = 1 - 2 sin^2(pi*t) */
            float s1 = sinpi_f(wpos), s2 = sinpi_f(2.0f * wpos);
            float w = 0.42f - 0.5f * (1.0f - 2.0f * s1 * s1) + 0.08f * (1.0f - 2.0f * s2 * s2);
            acc += h[k] * s * fc * w;
        }
        dst[i] = acc * ratio;                         /* keep the cab's gain: more taps per second at 48 kHz */
    }
    return n;
}

void chain_load_ir48(int slot, const float *h, int len)
{
    if (slot < 0 || slot >= IR_SLOTS) return;
    if (len > IR_LEN) len = IR_LEN;
    __asm__ volatile("cpsid i");
    for (int i = 0; i < IR_LEN; i++) s_ir[slot][i] = i < len ? h[i] : 0.0f;
    s_ir_valid[slot] = 1;
    s_ir_dirty |= 1u << slot;
    __asm__ volatile("cpsie i");
    chain_set_params(&s_user);
}

static const float *volatile s_model_req;     /* gesetzt im Main-Kontext, abgearbeitet im Audio-Block */
static volatile float s_model_trim = 1.0f;     /* linear, Ausgleich der Modell-Lautheit */
void chain_clear_model(void) { s_model_req = 0; s_model_clear = true; }
int chain_has_model(void) { return s_have_model; }
void chain_set_model(const float *weights, float trim_db)
{
    if (!weights) return;
    s_model_clear = false;
    s_model_trim = db2lin(trim_db);
    s_model_req = weights;
}

void chain_load_ir(int slot, const float *h, int len)
{
    if (slot < 0 || slot >= IR_SLOTS) return;
    static float tmp[IR_LEN];
    int n = resample_to_48k(h, len > IR_LEN_MOOER ? IR_LEN_MOOER : len, 44100.0f, tmp, IR_LEN);
    __asm__ volatile("cpsid i");
    for (int i = 0; i < IR_LEN; i++) s_ir[slot][i] = i < n ? tmp[i] : 0.0f;
    s_ir_valid[slot] = 1;
    s_ir_dirty |= 1u << slot;
    __asm__ volatile("cpsie i");
    chain_set_params(&s_user);
}

HOT static void eq_run(float *x, int n)
{
    for (int b = 0; b < 4; b++) {
        const bq_coef_t c = s_active.eq[b];
        float z1 = s_eq_state[b].z1, z2 = s_eq_state[b].z2;
        for (int i = 0; i < n; i++) {          /* transposed direct form II */
            float y = c.b0 * x[i] + z1;
            z1 = c.b1 * x[i] - c.a1 * y + z2;
            z2 = c.b2 * x[i] - c.a2 * y;
            x[i] = y;
        }
        s_eq_state[b].z1 = z1; s_eq_state[b].z2 = z2;
    }
}

HOT void chain_process(const float *in, float *outl, float *outr, int n)
{
    static float buf[CHAIN_BLOCK], buf2[CHAIN_BLOCK], bufr[CHAIN_BLOCK];
    if (s_active_seq != s_stage_seq) { s_active = s_stage; s_active_seq = s_stage_seq; }
    if (s_model_clear) { s_model_clear = false; s_have_model = false; s_cur_trim = 1.0f; }
    if (s_model_req) {                           /* Modellwechsel zwischen zwei Blocks */
        const float *w = s_model_req; s_model_req = 0;
        nam_a2l_init(&s_nam, w, NAM_A2L_NWEIGHTS);
        s_cur_trim = s_model_trim;
        s_have_model = true;
    }
    if (s_active.cab_on) {                       /* (re)load IR between blocks when needed */
        const int sl = s_active.ir_slot;
        if (sl != s_fir_slot || (s_ir_dirty & (1u << sl))) {
            s_ir_dirty &= ~(1u << sl);
            fir_set_ir(&s_fir, s_ir[sl], IR_LEN);
            s_fir_slot = sl;
        }
        const int sr = s_active.ir_slot_r;
        if (sr >= 0 && (sr != s_fir_slot_r || (s_ir_dirty & (1u << sr)))) {
            s_ir_dirty &= ~(1u << sr);
            fir_set_ir(&s_fir_r, s_ir[sr], IR_LEN);
            s_fir_slot_r = sr;
        }
    }
    tuner_feed(in, n);
    float pk = 0.0f;
    for (int i = 0; i < n; i++) { float a = in[i] < 0 ? -in[i] : in[i]; if (a > pk) pk = a; }
    pk *= s_active.in_trim;                      /* Anzeige und Gate sehen den eingestellten Pegel */
    if (pk > s_pk_in) s_pk_in = pk;
    const float g = s_active.in_gain;
    if (s_active.gate_on) {
        s_gate_env = pk > s_gate_env ? pk : s_gate_env * 0.92f;         /* ~8 ms Abfall (je Block) */
        if (s_gate_env > s_active.gate_thr) { s_gate_open = true; s_gate_hold = 75; }           /* 50 ms Hold */
        else if (s_gate_env < s_active.gate_thr * 0.7f) {                                        /* -3 dB Hysterese */
            if (s_gate_hold > 0) s_gate_hold--; else s_gate_open = false;
        }
        const float tgt = s_gate_open ? 1.0f : s_active.gate_floor;
        const float c = s_gate_open ? 0.02f : s_active.gate_rel;                                 /* Attack ~1 ms */
        float gg = s_gate_g;
        for (int i = 0; i < n; i++) { gg += (tgt - gg) * c; buf[i] = in[i] * g * gg; }
        s_gate_g = gg;
    } else {
        s_gate_open = true; s_gate_g = 1.0f; s_gate_env = 0.0f;
        for (int i = 0; i < n; i++) buf[i] = in[i] * g;
    }
    if (s_active.amp_on && s_have_model) nam_a2l_process(&s_nam, buf, buf2, n);
    else memcpy(buf2, buf, (size_t)n * sizeof(float));
    eq_run(buf2, n);
    const bool sep = s_active.cab_on && s_active.ir_slot_r >= 0;
    if (s_active.cab_on) fir_process(&s_fir, buf2, buf, n);
    else memcpy(buf, buf2, (size_t)n * sizeof(float));
    if (sep) fir_process(&s_fir_r, buf2, bufr, n);
    const float og = tuner_active() ? 0.0f : s_active.out_gain * s_cur_trim;      /* Stimmgeraet: Ausgang stumm */
    float po = 0.0f;
    for (int i = 0; i < n; i++) {
        outl[i] = buf[i] * og; outr[i] = (sep ? bufr[i] : buf[i]) * og;
        float a = outl[i] < 0 ? -outl[i] : outl[i], b = outr[i] < 0 ? -outr[i] : outr[i];
        if (b > a) a = b;
        if (a > po) po = a;
    }
    if (po > s_pk_out) s_pk_out = po;
    if (po > 0.98f) s_clip = true;
}

void chain_get_meters(chain_meters_t *m)
{
    __asm__ volatile("cpsid i");
    const float pi = s_pk_in, po = s_pk_out; const bool c = s_clip;
    s_pk_in = 0.0f; s_pk_out = 0.0f; s_clip = false;
    __asm__ volatile("cpsie i");
    m->in_db = lin2db(pi); m->out_db = lin2db(po); m->gate_open = s_gate_open; m->clip = c;
}
