/*
 * RPMsg over virtio, device side.
 *
 * Wire format is drivers/rpmsg/virtio_rpmsg_bus.c: a 16-byte header followed by
 * the payload, one message per virtqueue buffer.
 *
 * Direction convention, which is the thing most often got backwards:
 *
 *   vring 0 = Linux's rvq ("input"). Linux publishes *empty* buffers into it
 *             for the firmware to fill.  => firmware TX
 *   vring 1 = Linux's svq ("output"). Linux publishes *filled* buffers into it.
 *             => firmware RX
 */

#ifndef RPMSG_H
#define RPMSG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Reserved destination address of the name service (RPMSG_NS_ADDR). */
#define RPMSG_NS_ADDR 53

/* Address the firmware's endpoint listens on. */
#define RPMSG_LOCAL_ADDR 0x400

#define RPMSG_NAME_SIZE 32

#define RPMSG_NS_CREATE  0
#define RPMSG_NS_DESTROY 1

struct rpmsg_hdr {
    uint32_t src;
    uint32_t dst;
    uint32_t reserved;
    uint16_t len;
    uint16_t flags;
    uint8_t data[];
} __attribute__((packed));

struct rpmsg_ns_msg {
    char name[RPMSG_NAME_SIZE];
    uint32_t addr;
    uint32_t flags;
} __attribute__((packed));

/*
 * Called for every message addressed to the firmware's endpoint. `src` is the
 * remote address to reply to.
 */
typedef void (*rpmsg_rx_cb_t)(uint32_t src, const void *data, size_t len);

/*
 * Bring the transport up. `vring0_addr` and `vring1_addr` come from the
 * resource table after Linux has set DRIVER_OK. Returns false if either ring
 * address is unusable.
 */
bool rpmsg_init(uint32_t vring0_addr, uint32_t vring1_addr, uint16_t num,
                uint16_t align, rpmsg_rx_cb_t cb);

/* Announce the endpoint so Linux binds a driver and creates the device. */
bool rpmsg_announce(const char *name);

/* Send a message to `dst`. Returns false if no TX buffer is available. */
bool rpmsg_send(uint32_t dst, const void *data, size_t len);

/* Convenience wrapper for NUL-terminated strings. */
bool rpmsg_send_str(uint32_t dst, const char *s);

/*
 * Drain both rings. Call from the main loop after IPCC signals, and also
 * periodically so a missed doorbell cannot wedge the link.
 */
void rpmsg_poll(void);

/* Address of the last peer that talked to us, for unsolicited messages. */
uint32_t rpmsg_peer_addr(void);

_Static_assert(sizeof(struct rpmsg_hdr) == 16, "rpmsg_hdr must be 16 bytes");
_Static_assert(sizeof(struct rpmsg_ns_msg) == RPMSG_NAME_SIZE + 8,
               "rpmsg_ns_msg layout does not match virtio_rpmsg_bus.c");

#endif /* RPMSG_H */
