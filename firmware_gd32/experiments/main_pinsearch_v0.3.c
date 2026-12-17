/* v0.3: Pin-Suche per Binaercode. Jeder Kandidatenpin hat eine Nummer 1..N. Nach einer langen Pause
 * (Zyklusstart, alle aus) kommen 5 Phasen; in Phase k (k=0..4, Bit k) leuchten alle Pins, deren Nummer
 * Bit k gesetzt hat (3 s an, 1,5 s Pause). Aus den Phasen, in denen eine LED/der Backlight an war,
 * ergibt sich die Pin-Nummer. Display-Pins (PB0-9, PC13-15) bleiben unberuehrt. Takt HSI 8 MHz,
 * ca. 1 Mio. delay-Schritte = 1 s. g_heartbeat zaehlt Zyklen. */
#include "gd32f103.h"

typedef struct {
    uint32_t base;
    uint8_t pin;
} Pin;

/* Nummer = Index + 1 */
static const Pin pins[] = {
    {GPIOA_BASE, 2},  {GPIOA_BASE, 3},  {GPIOA_BASE, 4},  {GPIOA_BASE, 5},  {GPIOA_BASE, 6},   /* 1-5   */
    {GPIOA_BASE, 7},  {GPIOB_BASE, 10}, {GPIOB_BASE, 12}, {GPIOC_BASE, 0},  {GPIOC_BASE, 5},   /* 6-10  */
    {GPIOC_BASE, 9},  {GPIOC_BASE, 10}, {GPIOC_BASE, 11}, {GPIOA_BASE, 8},  {GPIOA_BASE, 15},  /* 11-15 */
    {GPIOB_BASE, 11}, {GPIOB_BASE, 13}, {GPIOB_BASE, 14}, {GPIOB_BASE, 15}, {GPIOC_BASE, 1},   /* 16-20 */
    {GPIOC_BASE, 2},  {GPIOC_BASE, 3},  {GPIOC_BASE, 4},  {GPIOC_BASE, 6},  {GPIOC_BASE, 7},   /* 21-25 */
    {GPIOC_BASE, 8},  {GPIOC_BASE, 12}, {GPIOD_BASE, 2},                                       /* 26-28 */
};
#define NPINS (sizeof(pins) / sizeof(pins[0]))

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

int main(void) {
    RCC_APB2ENR |= RCC_APB2ENR_IOPAEN | RCC_APB2ENR_IOPBEN | RCC_APB2ENR_IOPCEN | RCC_APB2ENR_IOPDEN |
                   RCC_APB2ENR_AFIOEN;
    /* JTAG aus, SWD an: gibt PA15 frei */
    AFIO_MAPR = (AFIO_MAPR & ~(7u << 24)) | (2u << 24);

    for (uint32_t i = 0; i < NPINS; i++) {
        pin_set(&pins[i], 0);
        pin_out(&pins[i]);
    }

    while (1) {
        g_heartbeat++;
        delay(5000000);
        for (uint32_t bit = 0; bit < 5; bit++) {
            for (uint32_t i = 0; i < NPINS; i++) {
                pin_set(&pins[i], ((i + 1) >> bit) & 1u);
            }
            delay(3000000);
            for (uint32_t i = 0; i < NPINS; i++) {
                pin_set(&pins[i], 0);
            }
            delay(1500000);
        }
    }
}
