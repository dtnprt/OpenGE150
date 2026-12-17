/* Stimmgeraet: Frequenz -> Note und Abweichung, nur 32-Bit-Ganzzahlen (kein libgcc noetig). Auch vom Host-Test genutzt. */
#include <stdint.h>
static const uint16_t tun_ref[12] = {16352, 17324, 18354, 19445, 20602, 21827, 23125, 24500, 25957, 27500, 29135, 30868};   /* C0..B0 in mHz (A4 = 440) */
static inline int tun_calc(uint32_t hz10, int32_t *c10) {                  /* Note n = Oktave*12 + Halbton (C0 = 0) und Abweichung in 0,1 Cent; nur 32-Bit-Ganzzahlen */
    const uint32_t f = hz10 * 100u;                                 /* mHz */
    uint32_t o = 0;
    while ((f >> o) >= 32704u && o < 12) o++;
    const int32_t fn = (int32_t)(f >> o);
    if (fn < 16352) return -1;
    int bj = 0; int32_t bz = 0, baz = 0x7FFFFFFF;
    for (int j = 0; j <= 12; j++) {
        const int32_t ref = j < 12 ? tun_ref[j] : 32704;
        const int32_t z = ((fn - ref) << 15) / (fn + ref);          /* ~ ln(r)/2 in 1/32768 */
        const int32_t az = z < 0 ? -z : z;
        if (az < baz) { baz = az; bz = z; bj = j; }
    }
    *c10 = (bz * 1082) / 1024;                                      /* 0,1 Cent = z * 34625 / 32768 */
    return (int)(o * 12u) + bj;
}
