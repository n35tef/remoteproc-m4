/*
 * Minimal STM32MP15x register definitions for the Cortex-M4 coprocessor.
 *
 * Deliberately dependency-free: no CMSIS, no ST HAL. Only what this firmware
 * actually touches is defined here.
 *
 * IMPORTANT: the M4 must use the RCC "MC_" (MCU domain) clock gating registers,
 * never the "MP_" (MPU domain) ones. The two domains gate independently, which
 * is what lets the M4 own a peripheral without Linux being able to switch its
 * clock off underneath it.
 */

#ifndef STM32MP1_H
#define STM32MP1_H

#include <stdint.h>

#define REG32(addr) (*(volatile uint32_t *)(uintptr_t)(addr))

#define BIT(n) (1UL << (n))

/* -------------------------------------------------------------------------
 * RCC - Reset and Clock Control
 * ------------------------------------------------------------------------- */

#define RCC_BASE 0x50000000UL

/* MCU-domain clock enable "set" registers (write 1 to enable; no RMW needed). */
#define RCC_MC_APB1ENSETR REG32(RCC_BASE + 0xA80)
#define RCC_MC_APB2ENSETR REG32(RCC_BASE + 0xA88)
#define RCC_MC_APB3ENSETR REG32(RCC_BASE + 0xA90)
#define RCC_MC_AHB2ENSETR REG32(RCC_BASE + 0xA98)
#define RCC_MC_AHB3ENSETR REG32(RCC_BASE + 0xAA0)
#define RCC_MC_AHB4ENSETR REG32(RCC_BASE + 0xAA8)

#define RCC_MC_AHB3ENSETR_IPCCEN BIT(12)

/* RCC_MC_AHB4ENSETR bits 0..10 map to GPIOA..GPIOK. */
#define RCC_GPIO_CLK_BIT(bank_index) BIT(bank_index)

/* -------------------------------------------------------------------------
 * GPIO
 * ------------------------------------------------------------------------- */

#define GPIOA_BASE 0x50002000UL
#define GPIO_BANK_STRIDE 0x1000UL

/* bank_index: 0 = GPIOA, 1 = GPIOB, ... 6 = GPIOG, ... */
#define GPIO_BASE(bank_index) (GPIOA_BASE + (uint32_t)(bank_index) * GPIO_BANK_STRIDE)

#define GPIO_MODER(base)   REG32((base) + 0x00)
#define GPIO_OTYPER(base)  REG32((base) + 0x04)
#define GPIO_OSPEEDR(base) REG32((base) + 0x08)
#define GPIO_PUPDR(base)   REG32((base) + 0x0C)
#define GPIO_IDR(base)     REG32((base) + 0x10)
#define GPIO_ODR(base)     REG32((base) + 0x14)
#define GPIO_BSRR(base)    REG32((base) + 0x18)
#define GPIO_AFRL(base)    REG32((base) + 0x20)
#define GPIO_AFRH(base)    REG32((base) + 0x24)

#define GPIO_MODE_INPUT  0U
#define GPIO_MODE_OUTPUT 1U
#define GPIO_MODE_AF     2U
#define GPIO_MODE_ANALOG 3U

#define GPIO_OTYPE_PUSHPULL  0U
#define GPIO_OTYPE_OPENDRAIN 1U

#define GPIO_SPEED_LOW      0U
#define GPIO_SPEED_MEDIUM   1U
#define GPIO_SPEED_HIGH     2U
#define GPIO_SPEED_VERYHIGH 3U

#define GPIO_PULL_NONE 0U
#define GPIO_PULL_UP   1U
#define GPIO_PULL_DOWN 2U

/* -------------------------------------------------------------------------
 * IPCC - Inter-Processor Communication Controller
 *
 * The A7 is "CPU1" and the M4 is "CPU2". Each side has an identical register
 * bank; CPU1's starts at offset 0x00 and CPU2's at 0x10.
 * ------------------------------------------------------------------------- */

#define IPCC_BASE 0x4C001000UL

#define IPCC_PROC_OFFSET 0x10UL
#define IPCC_CPU1_BASE (IPCC_BASE + 0x00)
#define IPCC_CPU2_BASE (IPCC_BASE + IPCC_PROC_OFFSET)

#define IPCC_XCR(base)    REG32((base) + 0x00) /* control  */
#define IPCC_XMR(base)    REG32((base) + 0x04) /* mask     */
#define IPCC_XSCR(base)   REG32((base) + 0x08) /* set/clear (write-only) */
#define IPCC_XTOYSR(base) REG32((base) + 0x0C) /* channel occupied status */

#define IPCC_XCR_RXOIE BIT(0)  /* RX occupied interrupt enable  */
#define IPCC_XCR_TXFIE BIT(16) /* TX free interrupt enable      */

/*
 * In xSCR: bit n clears "channel n occupied" (acknowledge a received message),
 * bit 16+n sets it (notify the other core).
 * In xMR: bits 0..15 mask RX-occupied per channel, bits 16..31 mask TX-free.
 * A mask bit of 1 means masked, 0 means enabled.
 */
#define IPCC_RX_BIT(chan) BIT(chan)
#define IPCC_TX_BIT(chan) BIT(16 + (chan))

/* -------------------------------------------------------------------------
 * Cortex-M4 core peripherals
 * ------------------------------------------------------------------------- */

#define SCB_BASE  0xE000ED00UL
#define SCB_CPACR REG32(SCB_BASE + 0x88)
#define SCB_SHCSR REG32(SCB_BASE + 0x24)
#define SCB_AIRCR REG32(SCB_BASE + 0x0C)
#define SCB_CCR   REG32(SCB_BASE + 0x14)

#define SCB_SHCSR_USGFAULTENA BIT(18)
#define SCB_SHCSR_BUSFAULTENA BIT(17)
#define SCB_SHCSR_MEMFAULTENA BIT(16)

#define NVIC_BASE 0xE000E100UL
#define NVIC_ISER(n) REG32(NVIC_BASE + 0x000 + (uint32_t)(n) * 4)
#define NVIC_ICER(n) REG32(NVIC_BASE + 0x080 + (uint32_t)(n) * 4)
#define NVIC_ICPR(n) REG32(NVIC_BASE + 0x180 + (uint32_t)(n) * 4)
#define NVIC_IPR(n)  REG32(NVIC_BASE + 0x300 + (uint32_t)(n) * 4)

/* SysTick */
#define SYSTICK_BASE 0xE000E010UL
#define SYSTICK_CTRL REG32(SYSTICK_BASE + 0x00)
#define SYSTICK_LOAD REG32(SYSTICK_BASE + 0x04)
#define SYSTICK_VAL  REG32(SYSTICK_BASE + 0x08)

#define SYSTICK_CTRL_ENABLE    BIT(0)
#define SYSTICK_CTRL_TICKINT   BIT(1)
#define SYSTICK_CTRL_CLKSOURCE BIT(2)

/*
 * STM32MP157 Cortex-M4 NVIC interrupt numbers (subset).
 * The M4 is IPCC processor 2, so it uses the RX1/TX1 lines.
 */
#define IRQ_IPCC_RX1 103
#define IRQ_IPCC_TX1 104

/* 150 external interrupts (0..149) on this part. */
#define NVIC_NUM_IRQS 150

static inline void nvic_enable_irq(uint32_t irq)
{
    NVIC_ICPR(irq >> 5) = BIT(irq & 0x1F);
    NVIC_ISER(irq >> 5) = BIT(irq & 0x1F);
}

static inline void nvic_disable_irq(uint32_t irq)
{
    NVIC_ICER(irq >> 5) = BIT(irq & 0x1F);
}

static inline void nvic_set_priority(uint32_t irq, uint8_t prio)
{
    volatile uint8_t *ipr = (volatile uint8_t *)(uintptr_t)(NVIC_BASE + 0x300);
    /* Only the upper bits of each priority byte are implemented. */
    ipr[irq] = (uint8_t)(prio << 4);
}

/* -------------------------------------------------------------------------
 * Barriers and misc intrinsics
 * ------------------------------------------------------------------------- */

static inline void dmb(void) { __asm__ volatile("dmb 0xF" ::: "memory"); }
static inline void dsb(void) { __asm__ volatile("dsb 0xF" ::: "memory"); }
static inline void isb(void) { __asm__ volatile("isb 0xF" ::: "memory"); }
static inline void wfi(void) { __asm__ volatile("wfi"); }

static inline uint32_t irq_save(void)
{
    uint32_t primask;
    __asm__ volatile("mrs %0, primask\n cpsid i" : "=r"(primask)::"memory");
    return primask;
}

static inline void irq_restore(uint32_t primask)
{
    __asm__ volatile("msr primask, %0" ::"r"(primask) : "memory");
}

#endif /* STM32MP1_H */
