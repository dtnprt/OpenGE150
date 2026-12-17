/* Host-Test Stimmgeraet-Rechnung: gcc -O2 tests/tun_calc_test.c -lm. Faelle nahe +-50 Cent koennen wegen der 0,1-Hz-Aufloesung zur Nachbarnote gehoeren und werden nicht gewertet. */
#include <stdio.h>
#include <math.h>
#include "../src/tun_calc.h"
int main(void) {
    int bad = 0, n = 0; double maxerr = 0;
    for (int note = 12; note < 12 * 8; note++) {           /* C1..B7 */
        for (int cents = -49; cents <= 49; cents += 7) {
            double f = 440.0 * pow(2.0, (note - 57 + cents / 100.0) / 12.0);   /* C0 = Index 0 -> A4 = 57 */
            unsigned hz10 = (unsigned)(f * 10 + 0.5);
            if (hz10 >= 16384) continue;
            double ref = hz10 / 10.0;
            int32_t c10; int got = tun_calc(hz10, &c10);
            double want_c = 1200.0 * log2(ref / (440.0 * pow(2.0, (note - 57) / 12.0)));   /* gegen die Note der Eingabe */
            double err = fabs(c10 / 10.0 - want_c); n++;
            if (err > 1.0 && got == note || got != note && (cents > -45 && cents < 45)) { if (bad++ < 8) printf("FAIL note %d cents %d: got %d c10 %d (want %.1f ct)\n", note, cents, got, c10, want_c); }
            if (got == note && err > maxerr) maxerr = err;
        }
    }
    printf("%d Faelle, %d Fehler, groesste Abweichung %.2f Cent\n", n, bad, maxerr);
    return bad != 0;
}
