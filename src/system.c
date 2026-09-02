#include "system.h"

#include "board.h"
#include "stm32mp1.h"

static volatile uint32_t tick_ms;

void rcc_enable_clock(volatile uint32_t *set_reg, uint32_t bit_mask)
{
    *set_reg = bit_mask;

    /* Read back so the write has landed before the peripheral is touched. */
    (void)*set_reg;
    dsb();
}

void rcc_enable_gpio_clock(uint32_t bank_index)
{
    rcc_enable_clock(&RCC_MC_AHB4ENSETR, RCC_GPIO_CLK_BIT(bank_index));
}

void systick_init(void)
{
    tick_ms = 0;

    SYSTICK_LOAD = (BOARD_MCU_CLK_HZ / 1000UL) - 1UL;
    SYSTICK_VAL = 0;
    SYSTICK_CTRL = SYSTICK_CTRL_CLKSOURCE | SYSTICK_CTRL_TICKINT |
                   SYSTICK_CTRL_ENABLE;
}

void SysTick_Handler(void)
{
    tick_ms++;
}

uint32_t millis(void)
{
    return tick_ms;
}

void delay_ms(uint32_t ms)
{
    uint32_t start = tick_ms;

    /* Unsigned subtraction, so this stays correct across the 49-day wrap. */
    while ((tick_ms - start) < ms) {
        __asm__ volatile("nop");
    }
}
