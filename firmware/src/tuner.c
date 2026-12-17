/* Stimmgeraet-Tonhoehe. Eingang -> Boxcar 4:1 (12 kHz) -> Ring 1024 -> NSDF ueber Fenster 512, Lags 8..420 (1500..28 Hz). */
#include <stdint.h>
#include "tuner.h"

#ifndef HOT
#ifdef __arm__
#define HOT __attribute__((section(".ramfunc")))
#else
#define HOT
#endif
#endif
#define TN 1024
#define TW 512
#define TLAG_MIN 8
#define TLAG_MAX 420
#define TFS 12000.0f

static float s_ring[TN];
static volatile uint32_t s_w;
static volatile int s_on;

void tuner_set(int on) { s_on = on ? 1 : 0; }
int tuner_active(void) { return s_on; }

HOT void tuner_feed(const float *in, int n)
{
    if (!s_on) return;
    uint32_t w = s_w;
    for (int i = 0; i + 3 < n; i += 4) {
        s_ring[w & (TN - 1)] = (in[i] + in[i + 1] + in[i + 2] + in[i + 3]) * 0.25f;
        w++;
    }
    s_w = w;
}

void tuner_pitch(unsigned *hz10, unsigned *conf)
{
    static float x[TN], ps[TN + 1], nsdf[TLAG_MAX + 2];
    *hz10 = 0; *conf = 0;
    const uint32_t w = s_w;
    float mean = 0.0f;
    for (int i = 0; i < TN; i++) { x[i] = s_ring[(w + (uint32_t)i) & (TN - 1)]; mean += x[i]; }
    mean *= 1.0f / TN;
    float e = 0.0f;
    ps[0] = 0.0f;
    for (int i = 0; i < TN; i++) { x[i] -= mean; ps[i + 1] = ps[i] + x[i] * x[i]; }
    e = ps[TN] * (1.0f / TN);
    if (e < 4e-6f) return;                                     /* RMS < ~ -54 dBFS: kein Signal */
    const float *a = x + (TN - TW - TLAG_MAX - 1);             /* neuestes Fenster: x[j], x[j+tau] mit j+tau <= TN-1 */
    const int base = TN - TW - TLAG_MAX - 1;
    for (int t = TLAG_MIN - 1; t <= TLAG_MAX + 1; t++) {
        float acf = 0.0f;
        for (int j = 0; j < TW; j++) acf += a[j] * a[j + t];
        const float m = (ps[base + TW] - ps[base]) + (ps[base + t + TW] - ps[base + t]);
        nsdf[t] = m > 1e-12f ? 2.0f * acf / m : 0.0f;
    }
    int t = TLAG_MIN;
    while (t < TLAG_MAX && nsdf[t] > 0.0f) t++;                /* erste Spitze (Lag 0) ueberspringen */
    float best = 0.0f; int bt = 0;
    int pk_t[24]; float pk_v[24]; int np = 0;
    while (t < TLAG_MAX && np < 24) {                          /* positive Bereiche, je ein Maximum */
        while (t < TLAG_MAX && nsdf[t] <= 0.0f) t++;
        float mv = 0.0f; int mt = 0;
        while (t < TLAG_MAX && nsdf[t] > 0.0f) { if (nsdf[t] > mv) { mv = nsdf[t]; mt = t; } t++; }
        if (mt) { pk_t[np] = mt; pk_v[np] = mv; np++; if (mv > best) best = mv; }
    }
    if (!np || best < 0.6f) return;
    for (int k = 0; k < np; k++) if (pk_v[k] >= 0.9f * best) { bt = pk_t[k]; break; }
    if (bt <= TLAG_MIN || bt >= TLAG_MAX) return;
    const float p = nsdf[bt - 1], q = nsdf[bt], r = nsdf[bt + 1], d = p - 2.0f * q + r;
    const float delta = d != 0.0f ? 0.5f * (p - r) / d : 0.0f;
    const float f = TFS / ((float)bt + delta);
    *hz10 = (unsigned)(f * 10.0f + 0.5f);
    const float c = pk_v[0] > 1.0f ? 1.0f : q;
    *conf = (unsigned)(c * 127.0f);
}
