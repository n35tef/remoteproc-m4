/*
 * IPCC mailbox, M4 (CPU2) side.
 *
 * The IPCC has one register bank per core: CPU1 (Cortex-A7) at offset 0x00 and
 * CPU2 (Cortex-M4) at offset 0x10. Each bank has 6 channels.
 *
 * The stm32_rproc driver on the Linux side wires mailbox channels to virtqueue
 * ids: kicking virtqueue N sends on IPCC channel N. So:
 *
 *   channel 0 <-> vring 0 (M4 TX / Linux rvq)
 *   channel 1 <-> vring 1 (M4 RX / Linux svq)
 *
 * Protocol, from the M4's point of view:
 *   notify Linux    : set C2SCR bit 16+n   ("channel n now occupied")
 *   receive from A7 : C1TOC2SR bit n reads 1, service it, then set C2SCR bit n
 *                     to release the channel
 *   enable RX irq   : clear C2MR bit n (1 masks, 0 enables) and set C2CR RXOIE
 */

#ifndef IPCC_H
#define IPCC_H

#include <stdbool.h>
#include <stdint.h>

#define IPCC_CHAN_VRING0 0
#define IPCC_CHAN_VRING1 1
#define IPCC_NUM_CHANNELS 6

void ipcc_init(void);

/* Notify the A7 that channel `chan` has something to look at. */
void ipcc_notify(uint32_t chan);

/*
 * Consume the pending-receive flags set by the ISR. Returns a bitmask of
 * channels that were signalled since the last call, and clears them.
 */
uint32_t ipcc_take_pending(void);

/* Number of RX interrupts seen, for the trace log. */
uint32_t ipcc_rx_count(void);

#endif /* IPCC_H */
