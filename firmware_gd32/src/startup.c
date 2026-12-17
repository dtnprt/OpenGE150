/* Minimaler Cortex-M3-Start: eigene Vektortabelle direkt an 0x08000000, kein Mooer-Bootloader. */
#include <stdint.h>
#include "gd32f103.h"

extern uint32_t _estack, _etext, _sdata, _edata, _sbss, _ebss;
extern int main(void);

void Reset_Handler(void);
static void Default_Handler(void);

void NMI_Handler(void)        __attribute__((weak, alias("Default_Handler")));
void HardFault_Handler(void)  __attribute__((weak, alias("Default_Handler")));
void MemManage_Handler(void)  __attribute__((weak, alias("Default_Handler")));
void BusFault_Handler(void)   __attribute__((weak, alias("Default_Handler")));
void UsageFault_Handler(void) __attribute__((weak, alias("Default_Handler")));
void SVC_Handler(void)        __attribute__((weak, alias("Default_Handler")));
void PendSV_Handler(void)     __attribute__((weak, alias("Default_Handler")));
void SysTick_Handler(void)    __attribute__((weak, alias("Default_Handler")));
void USART1_IRQHandler(void)  __attribute__((weak, alias("Default_Handler")));
void USB_LP_CAN1_RX0_IRQHandler(void) __attribute__((weak, alias("Default_Handler")));

/* Cortex-M3: 16 Systemvektoren + bis zu 68 IRQs bei GD32F103 High-Density. Alle IRQ-Plaetze
 * EXPLIZIT auf Default_Handler legen (nicht nur NVIC beim Start abschalten!) - sonst liest die
 * NVIC bei einem vom Bootloader noch aktiven/anstehenden Interrupt hinter unserer (sonst zu
 * kurzen) Tabelle direkt Code als Adresse und springt ins Nichts (genau das hat vorhin den
 * Lockup ausgeloest). */
#define NUM_IRQ 90
__attribute__((section(".isr_vector"), used))
void (* const g_vectors[16 + NUM_IRQ])(void) = {
    [0] = (void (*)(void))&_estack,
    [1] = Reset_Handler,
    [2] = NMI_Handler,
    [3] = HardFault_Handler,
    [4] = MemManage_Handler,
    [5] = BusFault_Handler,
    [6] = UsageFault_Handler,
    [11] = SVC_Handler,
    [14] = PendSV_Handler,
    [15] = SysTick_Handler,
    [16 ... 16 + 19] = Default_Handler,
    [16 + 20] = USB_LP_CAN1_RX0_IRQHandler, /* IRQ 20 = USB */
    [16 + 21 ... 16 + 36] = Default_Handler,
    [16 + 37] = USART1_IRQHandler, /* IRQ 37 = USART1 */
    [16 + 38 ... 16 + NUM_IRQ - 1] = Default_Handler,
};

static void Default_Handler(void) {
    while (1) {
    }
}

void Reset_Handler(void) {
    /* Vom Bootloader übernehmen: dessen evtl. noch aktive Interrupts abschalten (unsere
     * Vektortabelle deckt nur die 16 Systemvektoren ab), dann erst unsere eigene Tabelle setzen. */
    NVIC_ICER0 = 0xFFFFFFFFu;
    NVIC_ICER1 = 0xFFFFFFFFu;
    NVIC_ICPR0 = 0xFFFFFFFFu;
    NVIC_ICPR1 = 0xFFFFFFFFu;
    SCB_VTOR = 0x08004000u;

    uint32_t *src = &_etext;
    uint32_t *dst = &_sdata;
    while (dst < &_edata) {
        *dst++ = *src++;
    }
    dst = &_sbss;
    while (dst < &_ebss) {
        *dst++ = 0;
    }
    main();
    while (1) {
    }
}
