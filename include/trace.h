/*
 * Trace buffer: the primary debug channel before any UART is enabled.
 *
 * The buffer is advertised to Linux through an RSC_TRACE entry in the resource
 * table, which makes remoteproc expose it as
 *
 *   /sys/kernel/debug/remoteproc/remoteproc0/trace0
 *
 * so `cat` on the A7 shows whatever the M4 has printed.
 */

#ifndef TRACE_H
#define TRACE_H

#include <stddef.h>
#include <stdint.h>

void trace_init(void);
void trace_write(const char *data, size_t len);
void trace_puts(const char *s);

/*
 * Supports %s %c %d %i %u %x %X %p %%, an optional zero-pad width (%08x) and
 * the 'l' length modifier. No floating point: this runs from an interrupt-
 * adjacent context and must stay small and non-reentrant-safe.
 */
void trace_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* Device address and size of the buffer, for the RSC_TRACE entry. */
uint32_t trace_buffer_addr(void);
uint32_t trace_buffer_size(void);

#endif /* TRACE_H */
