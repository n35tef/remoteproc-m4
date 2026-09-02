/*
 * Host-side mocks for the simulation test.
 *
 * Everything the firmware touches that is not portable: register accesses,
 * barriers and interrupt masking. The real headers (gpio.h, system.h, trace.h,
 * ipcc.h) are used unchanged and only their implementations are replaced, so
 * the code under test sees exactly the interfaces it sees on target.
 */

#ifndef STM32MP1_H
#define STM32MP1_H

#include <stdint.h>

#define BIT(n) (1UL << (n))

/* The simulation is single threaded, so a compiler barrier is the meaningful
 * part of these. */
static inline void dmb(void) { __asm__ volatile("" ::: "memory"); }
static inline void dsb(void) { __asm__ volatile("" ::: "memory"); }
static inline void isb(void) { __asm__ volatile("" ::: "memory"); }
static inline void wfi(void) { }

static inline uint32_t irq_save(void) { return 0; }
static inline void irq_restore(uint32_t primask) { (void)primask; }

#endif /* STM32MP1_H */
