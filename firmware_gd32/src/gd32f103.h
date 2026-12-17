/* GD32F103RET6 - registernah, ohne Hersteller-SDK (STM32F103-kompatible Peripherie-Adressen). */
#pragma once
#include <stdint.h>

#define REG32(addr) (*(volatile uint32_t *)(addr))

/* RCC */
#define RCC_BASE        0x40021000u
#define RCC_CR          REG32(RCC_BASE + 0x00)
#define RCC_CFGR        REG32(RCC_BASE + 0x04)
#define RCC_APB2ENR     REG32(RCC_BASE + 0x18)
#define RCC_APB1ENR     REG32(RCC_BASE + 0x1Cu)
#define RCC_AHBENR      REG32(RCC_BASE + 0x14u)

#define RCC_APB2ENR_IOPAEN  (1u << 2)
#define RCC_APB2ENR_IOPBEN  (1u << 3)
#define RCC_APB2ENR_IOPCEN  (1u << 4)
#define RCC_APB2ENR_IOPDEN  (1u << 5)
#define RCC_APB2ENR_AFIOEN  (1u << 0)

/* GPIO (Basis je Port, Offsets gleich) */
#define GPIOA_BASE      0x40010800u
#define GPIOB_BASE      0x40010C00u
#define GPIOC_BASE      0x40011000u
#define GPIOD_BASE      0x40011400u

#define GPIO_CRL(base)  REG32((base) + 0x00)
#define GPIO_CRH(base)  REG32((base) + 0x04)
#define GPIO_IDR(base)  REG32((base) + 0x08)
#define GPIO_ODR(base)  REG32((base) + 0x0C)
#define GPIO_BSRR(base) REG32((base) + 0x10)
#define GPIO_BRR(base)  REG32((base) + 0x14)

/* SCB/NVIC - zum sauberen Übernehmen vom Bootloader: eigene Vektortabelle setzen, alle vom
 * Bootloader evtl. noch aktiven Interrupts abschalten (unsere Tabelle deckt nur die 16
 * Systemvektoren ab, kein IRQ-Bereich). */
#define SCB_VTOR        REG32(0xE000ED08u)
#define NVIC_ISER0      REG32(0xE000E100u)
#define NVIC_ISER1      REG32(0xE000E104u)
#define NVIC_ICER0      REG32(0xE000E180u)
#define NVIC_ICER1      REG32(0xE000E184u)
#define NVIC_ICPR0      REG32(0xE000E280u)
#define NVIC_ICPR1      REG32(0xE000E284u)

/* AFIO (für SWJ_CFG, Remap) */
#define AFIO_BASE       0x40010000u
#define AFIO_MAPR       REG32(AFIO_BASE + 0x04)

/* USART1 (PA9 TX / PA10 RX, zum RT1052) */
#define USART1_BASE     0x40013800u
#define USART1_SR       REG32(USART1_BASE + 0x00)
#define USART1_DR       REG32(USART1_BASE + 0x04)
#define USART1_BRR      REG32(USART1_BASE + 0x08)
#define USART1_CR1      REG32(USART1_BASE + 0x0C)
