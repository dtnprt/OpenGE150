/* Minimal startup for i.MX RT1052 (Cortex-M7), no SDK. */
#include <stdint.h>
#include "rt1052.h"

extern uint32_t __stack_top, __data_start, __data_end, __data_load;
extern uint32_t __bss_start, __bss_end, __ramfunc_start, __ramfunc_end, __ramfunc_load;
extern uint32_t __vector_table;
int main(void);

/* Stock boot header: FCB (QSPI NOR, 4 MB), IVT -> 0x60002000, BootData, DCD (SEMC SDRAM 32 MB) */
__asm__(".section .boot_hdr,\"a\"\n"
        ".incbin \"src/boot_header_stock.bin\"\n"
        ".text\n");

void Default_Handler(void) { for (;;) { } }
void HardFault_Handler(void) __attribute__((weak, alias("Default_Handler")));
void SAI1_IRQHandler(void)   __attribute__((weak, alias("Default_Handler")));
void SAI2_IRQHandler(void)   __attribute__((weak, alias("Default_Handler")));
void PendSV_Handler(void)    __attribute__((weak, alias("Default_Handler")));
void LPUART5_IRQHandler(void) __attribute__((weak, alias("Default_Handler")));
void Reset_Handler(void);

#define NUM_IRQ 160
typedef void (*vec_t)(void);
__attribute__((section(".vectors"), used))
const vec_t vector_table[16 + NUM_IRQ] = {
    [0]  = (vec_t)&__stack_top,
    [1]  = Reset_Handler,
    [2]  = Default_Handler,      /* NMI */
    [3]  = HardFault_Handler,
    [4]  = Default_Handler, [5] = Default_Handler, [6] = Default_Handler,
    [11] = Default_Handler,      /* SVC */
    [14] = PendSV_Handler,       /* PendSV: audio block processing */
    [15] = Default_Handler,      /* SysTick */
    [16 + 24] = LPUART5_IRQHandler,
    [16 + 56] = SAI1_IRQHandler,
    [16 + 57] = SAI2_IRQHandler,
};

static void disable_watchdogs(void)
{
    /* WDOG1/2: clear enable, disable 16 s power-down counter */
    if (REG16(WDOG1_BASE + 0x0) & (1u << 2)) REG16(WDOG1_BASE + 0x0) &= ~(uint16_t)(1u << 2);
    if (REG16(WDOG2_BASE + 0x0) & (1u << 2)) REG16(WDOG2_BASE + 0x0) &= ~(uint16_t)(1u << 2);
    REG16(WDOG1_BASE + 0x8) = 0;
    REG16(WDOG2_BASE + 0x8) = 0;
    /* RTWDOG (enabled out of reset) */
    if (REG32(RTWDOG_BASE + 0x0) & (1u << 7)) {
        if (REG32(RTWDOG_BASE + 0x0) & (1u << 13)) {
            REG32(RTWDOG_BASE + 0x4) = 0xD928C520u;
        } else {
            REG32(RTWDOG_BASE + 0x4) = 0xC520u;
            REG32(RTWDOG_BASE + 0x4) = 0xD928u;
        }
        while (!(REG32(RTWDOG_BASE + 0x0) & (1u << 11))) { }   /* ULK */
        REG32(RTWDOG_BASE + 0x8) = 0xFFFF;
        REG32(RTWDOG_BASE + 0x0) = (REG32(RTWDOG_BASE + 0x0) & ~(1u << 7)) | (1u << 5);
    }
}

static void enable_icache(void)
{
    __asm__ volatile("dsb\n isb");
    REG32(0xE000EF50) = 0;                       /* ICIALLU */
    __asm__ volatile("dsb\n isb");
    REG32(0xE000ED14) |= (1u << 17);             /* CCR.IC */
    __asm__ volatile("dsb\n isb");
}

__attribute__((naked, noreturn)) void Reset_Handler(void)
{
    /* FlexRAM exactly like the Mooer firmware: DTCM 320 KB, ITCM 128 KB, OCRAM 64 KB.
     * Must happen before any RAM is used. GPR17 = bank map, GPR16 = use GPR17, GPR14 = TCM sizes. */
    __asm__ volatile(
        "cpsid i\n"
        "ldr r0, =0x400AC044\n ldr r1, =0x5FFAAAAA\n str r1, [r0]\n"
        "ldr r0, =0x400AC040\n ldr r1, =0x00200007\n str r1, [r0]\n"
        "ldr r0, =0x400AC038\n ldr r1, =0x00AA0000\n str r1, [r0]\n"
        "dsb\n isb\n"
        "ldr sp, =__stack_top\n b Reset_C\n");
}

__attribute__((noreturn, used)) void Reset_C(void)
{
    disable_watchdogs();
    REG32(0xE000E010) = 0;                                   /* SysTick off */
    REG32(0xE000ED08) = (uint32_t)&__vector_table;           /* VTOR */
    REG32(0xE000ED88) |= (0xFu << 20);                       /* FPU CP10/CP11 full access */
    __asm__ volatile("dsb\n isb");

    uint32_t *s, *d;
    for (s = &__ramfunc_load, d = &__ramfunc_start; d < &__ramfunc_end;) *d++ = *s++;
    for (s = &__data_load, d = &__data_start; d < &__data_end;) *d++ = *s++;
    for (d = &__bss_start; d < &__bss_end;) *d++ = 0;
    __asm__ volatile("dsb\n isb");

    enable_icache();
    __asm__ volatile("cpsie i");
    main();
    for (;;) { }
}
