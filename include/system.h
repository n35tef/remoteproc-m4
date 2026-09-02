/*
 * System bring-up: MCU-domain clock gating and a millisecond time base.
 */

#ifndef SYSTEM_H
#define SYSTEM_H

#include <stdint.h>

/*
 * Enable a peripheral clock in the MCU domain.
 *
 * `set_reg` must be one of the RCC_MC_*ENSETR registers. These are
 * write-1-to-set, so no read-modify-write and no lock is needed, and because
 * they are separate from Linux's RCC_MP_*ENSETR registers the A7 cannot gate
 * off a clock the M4 has enabled.
 */
void rcc_enable_clock(volatile uint32_t *set_reg, uint32_t bit_mask);

/* Enable the clock for GPIO bank `bank_index` (0 = GPIOA .. 8 = GPIOI). */
void rcc_enable_gpio_clock(uint32_t bank_index);

void systick_init(void);
uint32_t millis(void);
void delay_ms(uint32_t ms);

#endif /* SYSTEM_H */
