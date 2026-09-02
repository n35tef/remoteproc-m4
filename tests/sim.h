/*
 * Shared state between the mocks and the simulation test.
 */

#ifndef SIM_H
#define SIM_H

#include <stdbool.h>
#include <stdint.h>

struct sim_gpio {
    bool configured;
    uint8_t bank;
    uint8_t pin;
    bool level;
    uint32_t writes;
};

struct sim_ipcc {
    uint32_t notify_count[6];
};

extern struct sim_gpio sim_gpio;
extern struct sim_ipcc sim_ipcc;
extern int sim_trace_verbose;

void sim_advance_ms(uint32_t ms);

#endif /* SIM_H */
