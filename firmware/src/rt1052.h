/* Minimal register definitions for i.MX RT1052 (values cross-checked against GE150 stock firmware) */
#pragma once
#include <stdint.h>

#define REG32(a) (*(volatile uint32_t *)(a))
#define REG8(a)  (*(volatile uint8_t *)(a))
#define REG16(a) (*(volatile uint16_t *)(a))

#define CCM_BASE          0x400FC000u
#define CCM_CSCMR1        (CCM_BASE + 0x1C)
#define CCM_CSCDR1        (CCM_BASE + 0x24)
#define CCM_CS1CDR        (CCM_BASE + 0x28)
#define CCM_CS2CDR        (CCM_BASE + 0x2C)
#define CCM_CBCDR         (CCM_BASE + 0x14)
#define CCM_CBCMR         (CCM_BASE + 0x18)
#define CCM_CCGR(n)       (CCM_BASE + 0x68 + 4 * (n))

#define ANA_BASE          0x400D8000u
#define ANA_PLL_ARM       (ANA_BASE + 0x000)
#define ANA_PLL_USB1      (ANA_BASE + 0x010)
#define ANA_PLL_SYS       (ANA_BASE + 0x030)
#define ANA_PLL_AUDIO     (ANA_BASE + 0x070)
#define ANA_PLL_AUDIO_NUM (ANA_BASE + 0x080)
#define ANA_PLL_AUDIO_DEN (ANA_BASE + 0x090)
#define ANA_MISC2         (ANA_BASE + 0x170)

#define IOMUXC_BASE       0x401F8000u
#define IOMUXC_GPR1       (0x400AC000u + 0x04)

/* Pad index: EMC 0..41, AD_B0 42..57, AD_B1 58..73, B0 74..89, B1 90..105, SD_B0 106..111, SD_B1 112..123 */
#define PAD_AD_B0(n)      (42 + (n))
#define PAD_AD_B1(n)      (58 + (n))
#define PAD_B1(n)         (90 + (n))
#define PAD_SD_B1(n)      (112 + (n))
#define IOMUX_MUX(i)      (IOMUXC_BASE + 0x014 + 4 * (i))
#define IOMUX_PAD(i)      (IOMUXC_BASE + 0x204 + 4 * (i))
#define IOMUX_SEL(off)    (IOMUXC_BASE + (off))

#define GPIO1_BASE        0x401B8000u
#define GPIO2_BASE        0x401BC000u
#define GPIO_DR           0x00
#define GPIO_GDIR         0x04
#define GPIO_DR_SET       0x84
#define GPIO_DR_CLR       0x88
#define GPIO_DR_TOG       0x8C

#define LPUART1_BASE      0x40184000u
#define LPUART5_BASE      0x40194000u
#define DBG_UART          LPUART5_BASE
#define LPUART_BAUD       0x10
#define LPUART_STAT       0x14
#define LPUART_CTRL       0x18
#define LPUART_DATA       0x1C

#define SAI1_BASE         0x40384000u
#define SAI2_BASE         0x40388000u
#define SAI_TCSR 0x08
#define SAI_TCR1 0x0C
#define SAI_TCR2 0x10
#define SAI_TCR3 0x14
#define SAI_TCR4 0x18
#define SAI_TCR5 0x1C
#define SAI_TDR0 0x20
#define SAI_TFR0 0x40
#define SAI_TMR  0x60
#define SAI_RCSR 0x88
#define SAI_RCR1 0x8C
#define SAI_RCR2 0x90
#define SAI_RCR3 0x94
#define SAI_RCR4 0x98
#define SAI_RCR5 0x9C
#define SAI_RDR0 0xA0
#define SAI_RFR0 0xC0
#define SAI_RMR  0xE0
#define SAI_CSR_TE   (1u << 31)
#define SAI_CSR_BCE  (1u << 28)
#define SAI_CSR_FR   (1u << 25)
#define SAI_CSR_SR   (1u << 24)
#define SAI_CSR_WSF  (1u << 20)
#define SAI_CSR_SEF  (1u << 19)
#define SAI_CSR_FEF  (1u << 18)
#define SAI_CSR_FRF  (1u << 16)
#define SAI_CSR_FEIE (1u << 10)
#define SAI_CSR_FRIE (1u << 8)

#define WDOG1_BASE        0x400B8000u
#define WDOG2_BASE        0x400D0000u
#define RTWDOG_BASE       0x400BC000u

#define NVIC_ISER(n)      (0xE000E100u + 4 * (n))
#define NVIC_IPR(irq)     (0xE000E400u + (irq))
#define DEMCR             0xE000EDFCu
#define DWT_CTRL          0xE0001000u
#define DWT_CYCCNT        0xE0001004u

#define IRQ_SAI1 56
#define IRQ_SAI2 57
