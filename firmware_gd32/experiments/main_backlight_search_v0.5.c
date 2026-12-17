/* v0.5: Backlight-Suche mit LED-Phasenzaehler. Kandidaten (Nr. 1..14, 4 Bit) werden pro Phase k=1..4
 * nach Bit k-1 der Nummer eingeschaltet, Phase 5 schaltet alle Kandidaten ein (Kontrolle). Vor jeder
 * Phase blinken die LED-Pins (REV/TAP/EXP) k-mal. Ablauf je Zyklus: 5 s alles aus, dann Phasen 1..5. */
#include "gd32f103.h"

typedef struct {
    uint32_t base;
    uint8_t pin;
} Pin;

static const Pin cand[] = {
    {GPIOA_BASE, 8},  {GPIOA_BASE, 15}, {GPIOB_BASE, 11}, {GPIOB_BASE, 13}, {GPIOB_BASE, 14}, /* 1-5   */
    {GPIOB_BASE, 15}, {GPIOC_BASE, 1},  {GPIOC_BASE, 3},  {GPIOC_BASE, 4},  {GPIOC_BASE, 6},  /* 6-10  */
    {GPIOC_BASE, 7},  {GPIOC_BASE, 8},  {GPIOC_BASE, 12}, {GPIOD_BASE, 2},                    /* 11-14 */
};
static const Pin leds[] = {
    {GPIOA_BASE, 2}, {GPIOA_BASE, 3}, {GPIOA_BASE, 4},  {GPIOA_BASE, 5},  {GPIOA_BASE, 6},
    {GPIOA_BASE, 7}, {GPIOB_BASE, 10}, {GPIOB_BASE, 12}, {GPIOC_BASE, 0}, {GPIOC_BASE, 5},
    {GPIOC_BASE, 9}, {GPIOC_BASE, 10}, {GPIOC_BASE, 11},
};
#define NCAND (sizeof(cand) / sizeof(cand[0]))
#define NLEDS (sizeof(leds) / sizeof(leds[0]))

volatile uint32_t g_heartbeat;

static void delay(volatile uint32_t n) {
    while (n--) {
        __asm__ volatile("nop");
    }
}

static void pin_out(const Pin *p) {
    uint32_t sh = (p->pin & 7u) * 4u;
    if (p->pin < 8) {
        GPIO_CRL(p->base) = (GPIO_CRL(p->base) & ~(0xFu << sh)) | (0x2u << sh);
    } else {
        GPIO_CRH(p->base) = (GPIO_CRH(p->base) & ~(0xFu << sh)) | (0x2u << sh);
    }
}

static void pin_set(const Pin *p, int on) {
    if (on) {
        GPIO_BSRR(p->base) = 1u << p->pin;
    } else {
        GPIO_BRR(p->base) = 1u << p->pin;
    }
}

static void set_leds(int on) {
    for (uint32_t i = 0; i < NLEDS; i++) {
        pin_set(&leds[i], on);
    }
}

int main(void) {
    RCC_APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_IOPBEN | RCC_APB2ENR_IOPCEN | RCC_APB2ENR_IOPDEN |
                   RCC_APB2ENR_AFIOEN;
    AFIO_MAPR = (AFIO_MAPR & ~(7u << 24)) | (2u << 24); /* JTAG aus, SWD an: gibt PA15 frei */

    for (uint32_t i = 0; i < NCAND; i++) {
        pin_set(&cand[i], 0);
        pin_out(&cand[i]);
    }
    for (uint32_t i = 0; i < NLEDS; i++) {
        pin_set(&leds[i], 0);
        pin_out(&leds[i]);
    }

    while (1) {
        g_heartbeat++;
        delay(5000000);
        for (uint32_t k = 1; k <= 5; k++) {
            for (uint32_t b = 0; b < k; b++) {
                set_leds(1);
                delay(300000);
                set_leds(0);
                delay(300000);
            }
            delay(1000000);
            for (uint32_t i = 0; i < NCAND; i++) {
                pin_set(&cand[i], k == 5 ? 1 : (((i + 1) >> (k - 1)) & 1u));
            }
            delay(3000000);
            for (uint32_t i = 0; i < NCAND; i++) {
                pin_set(&cand[i], 0);
            }
            delay(1500000);
        }
    }
}
