/*
 * Virtio split virtqueue layout (virtio 1.0, section 2.4).
 *
 * Only what the device side needs. The memory these structures describe lives
 * in SRAM3 and is written by both cores, so it is always accessed through
 * volatile pointers with explicit barriers.
 */

#ifndef VIRTIO_RING_H
#define VIRTIO_RING_H

#include <stdint.h>

/* This descriptor continues via the "next" field. */
#define VRING_DESC_F_NEXT 1
/* Buffer is device-write-only (otherwise device-read-only). */
#define VRING_DESC_F_WRITE 2
/* Buffer contains a list of buffer descriptors. */
#define VRING_DESC_F_INDIRECT 4

/* The driver does not want an interrupt when buffers are consumed. */
#define VRING_AVAIL_F_NO_INTERRUPT 1
/* The device does not want a notification when buffers are added. */
#define VRING_USED_F_NO_NOTIFY 1

struct vring_desc {
    uint64_t addr;
    uint32_t len;
    uint16_t flags;
    uint16_t next;
} __attribute__((packed));

struct vring_avail {
    uint16_t flags;
    uint16_t idx;
    uint16_t ring[]; /* followed by uint16_t used_event when EVENT_IDX */
} __attribute__((packed));

struct vring_used_elem {
    uint32_t id;
    uint32_t len;
} __attribute__((packed));

struct vring_used {
    uint16_t flags;
    uint16_t idx;
    struct vring_used_elem ring[]; /* followed by uint16_t avail_event */
} __attribute__((packed));

_Static_assert(sizeof(struct vring_desc) == 16, "vring_desc must be 16 bytes");
_Static_assert(sizeof(struct vring_used_elem) == 8,
               "vring_used_elem must be 8 bytes");

#endif /* VIRTIO_RING_H */