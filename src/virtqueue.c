#include "virtqueue.h"

#include "stm32mp1.h"
#include "trace.h"

static uint32_t align_up(uint32_t value, uint32_t align)
{
    return (value + align - 1U) & ~(align - 1U);
}

/*
 * Mirrors Linux's vring_size(). Used only to assert that a ring fits in its
 * 4 KiB carveout; with num = 16 and align = 16 the total is 438 bytes.
 */
static uint32_t vring_total_size(uint16_t num, uint16_t align)
{
    uint32_t desc_avail = (uint32_t)num * sizeof(struct vring_desc) +
                          sizeof(uint16_t) * (3U + (uint32_t)num);

    return align_up(desc_avail, align) + sizeof(uint16_t) * 3U +
           (uint32_t)num * sizeof(struct vring_used_elem);
}

void vq_init(struct virtqueue *vq, uint32_t base, uint16_t num, uint16_t align,
             uint8_t notify_chan)
{
    uint32_t avail_addr;
    uint32_t used_addr;

    /*
     * Standard split-ring layout:
     *   desc  at base
     *   avail immediately after the descriptor table
     *   used  after avail, rounded up to the ring alignment
     */
    avail_addr = base + (uint32_t)num * sizeof(struct vring_desc);

    /*
     * avail is flags + idx + num ring entries + the used_event suffix, and the
     * used ring starts at the next multiple of the ring alignment.
     */
    used_addr = align_up(avail_addr + 4U + (uint32_t)num * sizeof(uint16_t) +
                             sizeof(uint16_t),
                         align);

    vq->desc = (volatile struct vring_desc *)(uintptr_t)base;
    vq->avail = (volatile struct vring_avail *)(uintptr_t)avail_addr;
    vq->used = (volatile struct vring_used *)(uintptr_t)used_addr;

    /* The vdev0vring carveouts are 4 KiB each. If a ring ever outgrows one,
     * this is the only place the mistake is visible. */
    if (vring_total_size(num, align) > 0x1000U) {
        trace_printf("vq: ring of %u descriptors does not fit in 4 KiB\n", num);
        vq->ready = false;
        return;
    }

    vq->num = num;
    vq->notify_chan = notify_chan;

    /*
     * A freshly created virtqueue starts with avail->idx == 0, so the device's
     * consume cursor must start at 0 too.
     *
     * This matters: rpmsg_probe() publishes all 16 TX buffers into vring0
     * *before* it sets DRIVER_OK, so by the time the firmware gets here
     * avail->idx already reads 16. Seeding last_avail_idx from it would make
     * the TX ring look permanently empty and the name service announcement
     * would never go out. remoteproc zeroes both vrings in rp_find_vq() before
     * the virtio device is created, so starting from 0 is also correct across
     * a stop/start cycle.
     */
    vq->last_avail_idx = 0;
    vq->ready = true;

    dmb();
    trace_printf("vq: desc=%p avail=%p used=%p num=%u avail_idx=%u chan=%u\n",
                 (void *)vq->desc, (void *)vq->avail, (void *)vq->used, num,
                 vq->avail->idx, notify_chan);
}

bool vq_has_avail(const struct virtqueue *vq)
{
    if (!vq->ready) {
        return false;
    }

    dmb();
    return vq->avail->idx != vq->last_avail_idx;
}

bool vq_get_avail_buf(struct virtqueue *vq, uint16_t *head, void **buf,
                      uint32_t *len)
{
    uint16_t avail_idx;
    uint16_t desc_idx;

    if (!vq->ready) {
        return false;
    }

    /* Ensure the descriptor contents the driver wrote are visible before the
     * index that publishes them is trusted. */
    dmb();
    avail_idx = vq->avail->idx;

    if (avail_idx == vq->last_avail_idx) {
        return false;
    }

    dmb();

    desc_idx = vq->avail->ring[vq->last_avail_idx % vq->num];
    if (desc_idx >= vq->num) {
        trace_printf("vq: bogus descriptor index %u, ring stalled\n", desc_idx);
        vq->ready = false;
        return false;
    }

    vq->last_avail_idx++;

    *head = desc_idx;
    *buf = (void *)(uintptr_t)(uint32_t)vq->desc[desc_idx].addr;
    *len = vq->desc[desc_idx].len;

    if ((vq->desc[desc_idx].flags & VRING_DESC_F_NEXT) != 0U) {
        /* rpmsg never chains, so this means something is badly out of sync.
         * Use the head only and log it rather than walking a chain we have no
         * way to reassemble. */
        trace_printf("vq: unexpected chained descriptor %u\n", desc_idx);
    }

    return true;
}

void vq_add_used_buf(struct virtqueue *vq, uint16_t head, uint32_t len)
{
    uint16_t used_idx;

    if (!vq->ready) {
        return;
    }

    used_idx = vq->used->idx;

    vq->used->ring[used_idx % vq->num].id = head;
    vq->used->ring[used_idx % vq->num].len = len;

    /* Publish the entry before the index that makes it visible. */
    dmb();
    vq->used->idx = used_idx + 1U;
    dsb();
}

bool vq_needs_notify(const struct virtqueue *vq)
{
    if (!vq->ready) {
        return false;
    }

    dmb();
    return (vq->avail->flags & VRING_AVAIL_F_NO_INTERRUPT) == 0U;
}
