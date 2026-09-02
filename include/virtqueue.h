/*
 * Device-side split virtqueue.
 *
 * The M4 is the virtio *device*; Linux is the *driver*. That means:
 *
 *   - the driver publishes buffers by appending descriptor indices to
 *     avail->ring and bumping avail->idx;
 *   - the device consumes them in order, tracking its own last_avail_idx, and
 *     returns them by appending to used->ring and bumping used->idx;
 *   - the device then notifies the driver over IPCC unless the driver has set
 *     VRING_AVAIL_F_NO_INTERRUPT.
 *
 * Descriptor chaining and indirect descriptors are not implemented: the rpmsg
 * bus always publishes single 512-byte buffers.
 */

#ifndef VIRTQUEUE_H
#define VIRTQUEUE_H

#include "virtio_ring.h"

#include <stdbool.h>
#include <stdint.h>

struct virtqueue {
    volatile struct vring_desc *desc;
    volatile struct vring_avail *avail;
    volatile struct vring_used *used;

    uint16_t num;
    uint16_t last_avail_idx; /* device-private consume cursor */

    uint8_t notify_chan; /* IPCC channel used to kick the driver */
    bool ready;
};

/*
 * Lay a virtqueue over the memory at `base`, which Linux allocated and whose
 * address the firmware read back from the resource table.
 */
void vq_init(struct virtqueue *vq, uint32_t base, uint16_t num, uint16_t align,
             uint8_t notify_chan);

/* True if the driver has published at least one unconsumed buffer. */
bool vq_has_avail(const struct virtqueue *vq);

/*
 * Take the next buffer the driver published.
 *
 * On success returns true and fills in the descriptor head index (needed to
 * hand the buffer back), the buffer address and its capacity.
 */
bool vq_get_avail_buf(struct virtqueue *vq, uint16_t *head, void **buf,
                      uint32_t *len);

/*
 * Return a buffer to the driver. `len` is how many bytes the device actually
 * wrote into it, 0 for a buffer the device only read.
 */
void vq_add_used_buf(struct virtqueue *vq, uint16_t head, uint32_t len);

/* True if the driver wants to be interrupted after buffers are returned. */
bool vq_needs_notify(const struct virtqueue *vq);

#endif /* VIRTQUEUE_H */
