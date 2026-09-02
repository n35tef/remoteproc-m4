/*
 * Host implementations of the platform services the firmware depends on.
 */

#include "gpio.h"
#include "ipcc.h"
#include "sim.h"
#include "system.h"
#include "trace.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* ---- GPIO ---------------------------------------------------------------- */

struct sim_gpio sim_gpio;

void gpio_config_output(struct gpio_pin p, bool initial)
{
    sim_gpio.configured = true;
    sim_gpio.bank = p.bank;
    sim_gpio.pin = p.pin;
    sim_gpio.level = initial;
    sim_gpio.writes = 0;
}

void gpio_config_input(struct gpio_pin p, uint32_t pull)
{
    (void)p;
    (void)pull;
}

void gpio_config_af(struct gpio_pin p, uint32_t af, uint32_t otype,
                    uint32_t speed, uint32_t pull)
{
    (void)p;
    (void)af;
    (void)otype;
    (void)speed;
    (void)pull;
}

void gpio_write(struct gpio_pin p, bool value)
{
    (void)p;
    sim_gpio.level = value;
    sim_gpio.writes++;
}

void gpio_toggle(struct gpio_pin p)
{
    (void)p;
    sim_gpio.level = !sim_gpio.level;
    sim_gpio.writes++;
}

bool gpio_read(struct gpio_pin p)
{
    (void)p;
    return sim_gpio.level;
}

bool gpio_read_output(struct gpio_pin p)
{
    (void)p;
    return sim_gpio.level;
}

/* ---- System -------------------------------------------------------------- */

static uint32_t sim_now_ms;

void rcc_enable_clock(volatile uint32_t *set_reg, uint32_t bit_mask)
{
    (void)set_reg;
    (void)bit_mask;
}

void rcc_enable_gpio_clock(uint32_t bank_index) { (void)bank_index; }

void systick_init(void) { sim_now_ms = 0; }

uint32_t millis(void) { return sim_now_ms; }

void delay_ms(uint32_t ms) { sim_now_ms += ms; }

void sim_advance_ms(uint32_t ms) { sim_now_ms += ms; }

/* ---- IPCC ---------------------------------------------------------------- */

struct sim_ipcc sim_ipcc;

void ipcc_init(void) { memset(&sim_ipcc, 0, sizeof(sim_ipcc)); }

void ipcc_notify(uint32_t chan)
{
    if (chan < IPCC_NUM_CHANNELS) {
        sim_ipcc.notify_count[chan]++;
    }
}

uint32_t ipcc_take_pending(void) { return 0; }

uint32_t ipcc_rx_count(void) { return 0; }

/* ---- Trace --------------------------------------------------------------- */

int sim_trace_verbose;

void trace_init(void) { }

uint32_t trace_buffer_addr(void) { return 0; }

uint32_t trace_buffer_size(void) { return 0; }

void trace_write(const char *data, size_t len)
{
    if (sim_trace_verbose) {
        fwrite(data, 1, len, stderr);
    }
}

void trace_puts(const char *s) { trace_write(s, strlen(s)); }

void trace_printf(const char *fmt, ...)
{
    va_list args;

    if (!sim_trace_verbose) {
        return;
    }

    fputs("    [fw] ", stderr);
    va_start(args, fmt);
    vfprintf(stderr, fmt, args);
    va_end(args);
}
