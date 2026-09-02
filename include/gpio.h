/*
 * Direct GPIO control for pins the M4 owns.
 *
 * The M4 programs MODER/OTYPER/OSPEEDR/PUPDR/AFR itself. That is true even when
 * the pin is listed in the device tree as an "RSVD" pinmux under &m4_rproc:
 * pinctrl-stm32's stm32_pmx_set_mux() returns early for RSVD without writing
 * any hardware, so the reservation keeps Linux off the pin but configures
 * nothing.
 */

#ifndef GPIO_H
#define GPIO_H

#include <stdbool.h>
#include <stdint.h>

struct gpio_pin {
    uint8_t bank; /* 0 = GPIOA, 1 = GPIOB, ... */
    uint8_t pin;  /* 0..15 */
};

/* Enables the bank clock and drives the pin as a push-pull output, starting
 * at `initial`. */
void gpio_config_output(struct gpio_pin p, bool initial);

/* Enables the bank clock and configures the pin as an input. `pull` is one of
 * GPIO_PULL_NONE / GPIO_PULL_UP / GPIO_PULL_DOWN. */
void gpio_config_input(struct gpio_pin p, uint32_t pull);

/* Enables the bank clock and routes the pin to alternate function `af`
 * (0..15). Used by the Phase 2 peripherals. */
void gpio_config_af(struct gpio_pin p, uint32_t af, uint32_t otype,
                    uint32_t speed, uint32_t pull);

void gpio_write(struct gpio_pin p, bool value);
void gpio_toggle(struct gpio_pin p);
bool gpio_read(struct gpio_pin p);

/* Reads back the output latch rather than the pad, so it reports what the M4
 * last drove even if something external is fighting it. */
bool gpio_read_output(struct gpio_pin p);

#endif /* GPIO_H */
