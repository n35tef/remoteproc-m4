#include "gpio.h"

#include "board.h"
#include "stm32mp1.h"
#include "system.h"

static uint32_t bank_base(struct gpio_pin p)
{
    return GPIO_BASE(p.bank);
}

/* Two-bit-per-pin fields: MODER, OSPEEDR, PUPDR. */
static void set_field2(volatile uint32_t *reg, uint32_t pin, uint32_t value)
{
    uint32_t shift = pin * 2U;
    uint32_t v = *reg;

    v &= ~(0x3UL << shift);
    v |= (value & 0x3UL) << shift;
    *reg = v;
}

/* One-bit-per-pin field: OTYPER. */
static void set_field1(volatile uint32_t *reg, uint32_t pin, uint32_t value)
{
    uint32_t v = *reg;

    v &= ~(0x1UL << pin);
    v |= (value & 0x1UL) << pin;
    *reg = v;
}

static void set_af(uint32_t base, uint32_t pin, uint32_t af)
{
    volatile uint32_t *reg;
    uint32_t shift;
    uint32_t v;

    if (pin < 8U) {
        reg = &GPIO_AFRL(base);
        shift = pin * 4U;
    } else {
        reg = &GPIO_AFRH(base);
        shift = (pin - 8U) * 4U;
    }

    v = *reg;
    v &= ~(0xFUL << shift);
    v |= (af & 0xFUL) << shift;
    *reg = v;
}

void gpio_config_output(struct gpio_pin p, bool initial)
{
    uint32_t base;
    uint32_t primask;

    rcc_enable_gpio_clock(p.bank);
    base = bank_base(p);

    primask = irq_save();

    /* Set the level before switching the pin to an output so it never glitches
     * to the opposite state for a few cycles. */
    GPIO_BSRR(base) = initial ? (1UL << p.pin) : (1UL << (p.pin + 16U));

    set_field1(&GPIO_OTYPER(base), p.pin, GPIO_OTYPE_PUSHPULL);
    set_field2(&GPIO_OSPEEDR(base), p.pin, GPIO_SPEED_LOW);
    set_field2(&GPIO_PUPDR(base), p.pin, GPIO_PULL_NONE);
    set_field2(&GPIO_MODER(base), p.pin, GPIO_MODE_OUTPUT);

    irq_restore(primask);
    dsb();
}

void gpio_config_input(struct gpio_pin p, uint32_t pull)
{
    uint32_t base;
    uint32_t primask;

    rcc_enable_gpio_clock(p.bank);
    base = bank_base(p);

    primask = irq_save();

    set_field2(&GPIO_PUPDR(base), p.pin, pull);
    set_field2(&GPIO_MODER(base), p.pin, GPIO_MODE_INPUT);

    irq_restore(primask);
    dsb();
}

void gpio_config_af(struct gpio_pin p, uint32_t af, uint32_t otype,
                    uint32_t speed, uint32_t pull)
{
    uint32_t base;
    uint32_t primask;

    rcc_enable_gpio_clock(p.bank);
    base = bank_base(p);

    primask = irq_save();

    set_af(base, p.pin, af);
    set_field1(&GPIO_OTYPER(base), p.pin, otype);
    set_field2(&GPIO_OSPEEDR(base), p.pin, speed);
    set_field2(&GPIO_PUPDR(base), p.pin, pull);
    set_field2(&GPIO_MODER(base), p.pin, GPIO_MODE_AF);

    irq_restore(primask);
    dsb();
}

void gpio_write(struct gpio_pin p, bool value)
{
    /* BSRR is write-only and atomic, so no critical section is needed. */
    GPIO_BSRR(bank_base(p)) = value ? (1UL << p.pin) : (1UL << (p.pin + 16U));
}

void gpio_toggle(struct gpio_pin p)
{
    uint32_t base = bank_base(p);
    uint32_t primask = irq_save();

    if ((GPIO_ODR(base) & (1UL << p.pin)) != 0U) {
        GPIO_BSRR(base) = 1UL << (p.pin + 16U);
    } else {
        GPIO_BSRR(base) = 1UL << p.pin;
    }

    irq_restore(primask);
}

bool gpio_read(struct gpio_pin p)
{
    return (GPIO_IDR(bank_base(p)) & (1UL << p.pin)) != 0U;
}

bool gpio_read_output(struct gpio_pin p)
{
    return (GPIO_ODR(bank_base(p)) & (1UL << p.pin)) != 0U;
}
