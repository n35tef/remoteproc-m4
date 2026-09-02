/*
 * ASCII command service exposed over RPMsg.
 *
 * Deliberately plain text so the whole stack can be exercised from a shell:
 *
 *   echo "led on" > /dev/ttyRPMSG0
 *   cat /dev/ttyRPMSG0
 */

#ifndef COMMAND_H
#define COMMAND_H

#include <stddef.h>
#include <stdint.h>

void command_init(void);

/* RPMsg receive callback. */
void command_handle(uint32_t src, const void *data, size_t len);

/* Drives the autonomous blink timer; call from the main loop. */
void command_tick(void);

#endif /* COMMAND_H */
