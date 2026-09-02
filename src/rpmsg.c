#include "rpmsg.h"

#include "ipcc.h"
#include "stm32mp1.h"
#include "trace.h"
#include "virtqueue.h"

#include <inttypes.h>

/*
 * vring 0 carries buffers the firmware fills  -> firmware TX
 * vring 1 carries buffers Linux has filled    -> firmware RX
 */
static struct virtqueue tx_vq;
static struct virtqueue rx_vq;

static rpmsg_rx_cb_t rx_callback;
static uint32_t peer_addr;
static bool transport_up;

static void copy_bytes(void *dst, const void *src, size_t len)
{
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;

    for (size_t i = 0; i < len; i++) {
        d[i] = s[i];
    }
}

static void zero_bytes(void *dst, size_t len)
{
    uint8_t *d = (uint8_t *)dst;

    for (size_t i = 0; i < len; i++) {
        d[i] = 0;
    }
}

static size_t str_len(const char *s)
{
    size_t n = 0;

    while (s[n] != '\0') {
        n++;
    }
    return n;
}

/*
 * The vring addresses come from memory Linux allocated, so sanity check them
 * rather than faulting on a null or wildly out-of-range pointer. Everything
 * shared with the A7 lives in the MCU SRAM window.
 */
static bool addr_plausible(uint32_t addr)
{
    return addr >= 0x10000000U && addr < 0x10060000U && (addr & 0x3U) == 0U;
}

bool rpmsg_init(uint32_t vring0_addr, uint32_t vring1_addr, uint16_t num,
                uint16_t align, rpmsg_rx_cb_t cb)
{
    if (!addr_plausible(vring0_addr) || !addr_plausible(vring1_addr)) {
        trace_printf("rpmsg: implausible vring addresses %08" PRIx32 " / %08" PRIx32 "\n",
                     vring0_addr, vring1_addr);
        return false;
    }

    rx_callback = cb;
    peer_addr = 0;

    vq_init(&tx_vq, vring0_addr, num, align, IPCC_CHAN_VRING0);
    vq_init(&rx_vq, vring1_addr, num, align, IPCC_CHAN_VRING1);

    transport_up = true;
    return true;
}

uint32_t rpmsg_peer_addr(void)
{
    return peer_addr;
}

/* ------------------------------------------------------------------------- */

static bool rpmsg_send_from(uint32_t src, uint32_t dst, const void *data,
                            size_t len)
{
    struct rpmsg_hdr *hdr;
    void *buf;
    uint32_t buf_len;
    uint16_t head;

    if (!transport_up) {
        return false;
    }

    if (!vq_get_avail_buf(&tx_vq, &head, &buf, &buf_len)) {
        /* Linux has not replenished the TX ring yet. */
        return false;
    }

    if (buf_len < sizeof(struct rpmsg_hdr)) {
        trace_printf("rpmsg: tx buffer too small (%" PRIu32 ")\n", buf_len);
        vq_add_used_buf(&tx_vq, head, 0);
        return false;
    }

    if (len > buf_len - sizeof(struct rpmsg_hdr)) {
        len = buf_len - sizeof(struct rpmsg_hdr);
    }

    hdr = (struct rpmsg_hdr *)buf;
    hdr->src = src;
    hdr->dst = dst;
    hdr->reserved = 0;
    hdr->len = (uint16_t)len;
    hdr->flags = 0;
    copy_bytes(hdr->data, data, len);

    vq_add_used_buf(&tx_vq, head, (uint32_t)(sizeof(struct rpmsg_hdr) + len));

    if (vq_needs_notify(&tx_vq)) {
        ipcc_notify(IPCC_CHAN_VRING0);
    }

    return true;
}

bool rpmsg_send(uint32_t dst, const void *data, size_t len)
{
    return rpmsg_send_from(RPMSG_LOCAL_ADDR, dst, data, len);
}

bool rpmsg_send_str(uint32_t dst, const char *s)
{
    return rpmsg_send(dst, s, str_len(s));
}

bool rpmsg_announce(const char *name)
{
    struct rpmsg_ns_msg ns;
    size_t name_len = str_len(name);

    if (name_len >= RPMSG_NAME_SIZE) {
        name_len = RPMSG_NAME_SIZE - 1;
    }

    zero_bytes(&ns, sizeof(ns));
    copy_bytes(ns.name, name, name_len);
    ns.addr = RPMSG_LOCAL_ADDR;
    ns.flags = RPMSG_NS_CREATE;

    if (!rpmsg_send_from(RPMSG_LOCAL_ADDR, RPMSG_NS_ADDR, &ns, sizeof(ns))) {
        /* No TX buffer yet. The caller retries, so stay quiet rather than
         * flooding the trace buffer. */
        return false;
    }

    trace_printf("rpmsg: announced \"%s\" on address %u\n", name,
                 RPMSG_LOCAL_ADDR);
    return true;
}

/* ------------------------------------------------------------------------- */

static void rpmsg_process_rx(void)
{
    uint16_t head;
    void *buf;
    uint32_t buf_len;
    bool consumed = false;

    while (vq_get_avail_buf(&rx_vq, &head, &buf, &buf_len)) {
        struct rpmsg_hdr *hdr = (struct rpmsg_hdr *)buf;

        consumed = true;

        if (buf_len < sizeof(struct rpmsg_hdr)) {
            trace_printf("rpmsg: runt buffer (%" PRIu32 " bytes)\n", buf_len);
        } else if (hdr->len > buf_len - sizeof(struct rpmsg_hdr)) {
            trace_printf("rpmsg: bad length %u in %" PRIu32 " byte buffer\n", hdr->len,
                         buf_len);
        } else {
            peer_addr = hdr->src;
            if (rx_callback != NULL) {
                rx_callback(hdr->src, hdr->data, hdr->len);
            }
        }

        /* Hand the buffer straight back; the callback is synchronous and has
         * already copied anything it needs. */
        vq_add_used_buf(&rx_vq, head, 0);
    }

    if (consumed && vq_needs_notify(&rx_vq)) {
        ipcc_notify(IPCC_CHAN_VRING1);
    }
}

void rpmsg_poll(void)
{
    if (!transport_up) {
        return;
    }

    rpmsg_process_rx();
}
