/* Host-Test der Tonhoehenerkennung: gcc -O2 -Isrc tests/tuner_test.c src/tuner.c -lm */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "tuner.h"
static int fails;
static void run(const char *name, double f0, double lvl, int harm, double noise, double want_hz) {
    tuner_set(1);
    float buf[32];
    double ph = 0;
    for (int blk = 0; blk < 200; blk++) {
        for (int i = 0; i < 32; i++) {
            double s = 0;
            for (int h = 1; h <= harm; h++) s += sin(ph * h) / (double)h;
            ph += 2 * M_PI * f0 / 48000.0;
            buf[i] = (float)(lvl * s * 0.5 + noise * ((rand() / (double)RAND_MAX) - 0.5));
        }
        tuner_feed(buf, 32);
    }
    unsigned hz10, conf; tuner_pitch(&hz10, &conf);
    double got = hz10 / 10.0, cents = want_hz > 0 && hz10 ? 1200.0 * log2(got / want_hz) : 0;
    int ok = want_hz == 0 ? hz10 == 0 : (hz10 && fabs(cents) < 3.0);
    printf("%s %-28s soll %7.2f Hz, ist %7.1f Hz (%+.1f ct), conf %u\n", ok ? "ok  " : "FAIL", name, want_hz, got, cents, conf);
    if (!ok) fails++;
    tuner_set(0);
}
int main(void) {
    run("E2 82.41 Hz, 6 Obertoene", 82.41, 0.5, 6, 0.0, 82.41);
    run("A2 110 Hz, Grundton schwach", 110.0, 0.5, 1, 0.0, 110.0);
    run("D3 146.83 Hz", 146.83, 0.3, 4, 0.01, 146.83);
    run("G3 196 Hz", 196.0, 0.3, 5, 0.0, 196.0);
    run("B3 246.94 Hz", 246.94, 0.3, 5, 0.0, 246.94);
    run("E4 329.63 Hz", 329.63, 0.3, 4, 0.0, 329.63);
    run("E5 659.26 Hz", 659.26, 0.3, 3, 0.0, 659.26);
    run("tiefes B Bass 30.87 Hz", 30.87, 0.5, 3, 0.0, 30.87);
    run("A4 440 leise (-45 dB)", 440.0, 0.01, 2, 0.0, 440.0);
    run("Stille", 100.0, 0.0, 1, 0.0, 0);
    run("Rauschen", 100.0, 0.0, 1, 0.3, 0);
    return fails;
}
