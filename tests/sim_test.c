/*
 * Host-side simulation of the Linux side of the link.
 *
 * This drives the *real* virtqueue.c, rpmsg.c and command.c through a pair of
 * split virtqueues laid out exactly as Linux lays them out, in memory mapped at
 * the same addresses the STM32MP15 device tree carveouts use. That exercises
 * the parts that cannot be checked by inspecting the ELF: ring geometry, index
 * wrapping, message framing, buffer recycling and the command parser.
 *
 * The driver side below deliberately computes the ring layout with Linux's own
 * vring_init() formula rather than reusing the firmware's, so a mistake in
 * either one shows up as a failed test.
 */

#include "board.h"
#include "command.h"
#include "rpmsg.h"
#include "sim.h"
#include "virtio_ring.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

/* Matches stm32mp151.dtsi. */
#define SHARED_BASE 0x10040000UL
#define SHARED_SIZE 0x10000UL

#define VRING0_ADDR 0x10040000UL /* M4 TX, Linux rvq */
#define VRING1_ADDR 0x10041000UL /* M4 RX, Linux svq */
#define BUFFER_BASE 0x10042000UL

#define VRING_NUM   16
#define VRING_ALIGN 16
#define BUF_SIZE    512
#define NUM_BUFS    32

#define LINUX_ADDR 1025

static int failures;
static int checks;

#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        checks++;                                                              \
        if (!(cond)) {                                                         \
            failures++;                                                        \
            printf("  FAIL %s:%d: ", __FILE__, __LINE__);                      \
            printf(__VA_ARGS__);                                               \
            printf("\n");                                                      \
        }                                                                      \
    } while (0)

/* ------------------------------------------------------------------------- */
/* The driver (Linux) side of a split virtqueue.                              */
/* ------------------------------------------------------------------------- */

struct drv_vq {
    struct vring_desc *desc;
    struct vring_avail *avail;
    struct vring_used *used;
    uint16_t num;
    uint16_t avail_idx;  /* shadow of avail->idx */
    uint16_t last_used;  /* consume cursor for the used ring */
};

static uint32_t linux_vring_used_offset(uint32_t base, uint16_t num,
                                        uint16_t align)
{
    /* From include/uapi/linux/virtio_ring.h:
     *   vr->used = (void *)(((uintptr_t)&vr->avail->ring[num] +
     *                        sizeof(__virtio16) + align - 1) & ~(align - 1)); */
    uint32_t after_avail = base + (uint32_t)num * 16U /* desc */
                           + 4U                       /* flags + idx */
                           + (uint32_t)num * 2U       /* ring */
                           + 2U;                      /* used_event */

    return (after_avail + align - 1U) & ~((uint32_t)align - 1U);
}

static void drv_vq_init(struct drv_vq *vq, uint32_t base, uint16_t num,
                        uint16_t align)
{
    vq->desc = (struct vring_desc *)(uintptr_t)base;
    vq->avail = (struct vring_avail *)(uintptr_t)(base + (uint32_t)num * 16U);
    vq->used =
        (struct vring_used *)(uintptr_t)linux_vring_used_offset(base, num, align);
    vq->num = num;
    vq->avail_idx = 0;
    vq->last_used = 0;
}

static void drv_post(struct drv_vq *vq, uint16_t desc_id, uint32_t addr,
                     uint32_t len, uint16_t flags)
{
    vq->desc[desc_id].addr = addr;
    vq->desc[desc_id].len = len;
    vq->desc[desc_id].flags = flags;
    vq->desc[desc_id].next = 0;

    vq->avail->ring[vq->avail_idx % vq->num] = desc_id;
    vq->avail_idx++;
    vq->avail->idx = vq->avail_idx;
}

/* Returns true and yields the next completed buffer, or false if none. */
static bool drv_take_used(struct drv_vq *vq, uint16_t *desc_id, uint32_t *len)
{
    if (vq->used->idx == vq->last_used) {
        return false;
    }

    *desc_id = (uint16_t)vq->used->ring[vq->last_used % vq->num].id;
    *len = vq->used->ring[vq->last_used % vq->num].len;
    vq->last_used++;

    return true;
}

/* ------------------------------------------------------------------------- */

static struct drv_vq rvq; /* vring0: Linux receives here, M4 transmits */
static struct drv_vq svq; /* vring1: Linux transmits here, M4 receives */

static uint16_t svq_next_desc;

static uint32_t buf_addr(unsigned int index)
{
    return (uint32_t)(BUFFER_BASE + (uint32_t)index * BUF_SIZE);
}

static void sim_reset(void)
{
    memset((void *)(uintptr_t)SHARED_BASE, 0, SHARED_SIZE);

    drv_vq_init(&rvq, VRING0_ADDR, VRING_NUM, VRING_ALIGN);
    drv_vq_init(&svq, VRING1_ADDR, VRING_NUM, VRING_ALIGN);

    /* rpmsg_probe() publishes every RX buffer before setting DRIVER_OK. */
    for (unsigned int i = 0; i < VRING_NUM; i++) {
        drv_post(&rvq, (uint16_t)i, buf_addr(i), BUF_SIZE, VRING_DESC_F_WRITE);
    }

    svq_next_desc = 0;
    memset(&sim_ipcc, 0, sizeof(sim_ipcc));
}

/* Send a message from Linux to the firmware. */
static void drv_send(uint32_t src, uint32_t dst, const char *payload)
{
    uint16_t desc_id = svq_next_desc % VRING_NUM;
    uint32_t addr = buf_addr(VRING_NUM + desc_id);
    struct rpmsg_hdr *hdr = (struct rpmsg_hdr *)(uintptr_t)addr;
    size_t len = strlen(payload);

    svq_next_desc++;

    hdr->src = src;
    hdr->dst = dst;
    hdr->reserved = 0;
    hdr->len = (uint16_t)len;
    hdr->flags = 0;
    memcpy(hdr->data, payload, len);

    drv_post(&svq, desc_id, addr, (uint32_t)(sizeof(*hdr) + len), 0);
}

/*
 * Collect one reply from the firmware, recycling the buffer the way
 * rpmsg_recv_done() does. Returns false if nothing was sent.
 */
static bool drv_recv(char *out, size_t out_size, uint32_t *src, uint32_t *dst)
{
    uint16_t desc_id;
    uint32_t used_len;
    struct rpmsg_hdr *hdr;
    size_t copy;

    if (!drv_take_used(&rvq, &desc_id, &used_len)) {
        return false;
    }

    hdr = (struct rpmsg_hdr *)(uintptr_t)(uint32_t)rvq.desc[desc_id].addr;

    if (src != NULL) {
        *src = hdr->src;
    }
    if (dst != NULL) {
        *dst = hdr->dst;
    }

    copy = hdr->len;
    if (copy > out_size - 1) {
        copy = out_size - 1;
    }
    memcpy(out, hdr->data, copy);
    out[copy] = '\0';

    /* Linux returns the buffer to the RX ring immediately. */
    drv_post(&rvq, desc_id, (uint32_t)rvq.desc[desc_id].addr, BUF_SIZE,
             VRING_DESC_F_WRITE);

    return true;
}

/* Reclaim the TX buffers the firmware handed back, as rpmsg_xmit_done() does. */
static unsigned int drv_reclaim_svq(void)
{
    uint16_t desc_id;
    uint32_t len;
    unsigned int n = 0;

    while (drv_take_used(&svq, &desc_id, &len)) {
        n++;
    }

    return n;
}

/* One request/response round trip. */
static bool round_trip(const char *cmd, char *reply, size_t reply_size)
{
    uint32_t src = 0;
    uint32_t dst = 0;

    drv_send(LINUX_ADDR, RPMSG_LOCAL_ADDR, cmd);
    rpmsg_poll();
    drv_reclaim_svq();

    if (!drv_recv(reply, reply_size, &src, &dst)) {
        return false;
    }

    CHECK(src == RPMSG_LOCAL_ADDR, "reply src is %u, expected %u", src,
          RPMSG_LOCAL_ADDR);
    CHECK(dst == LINUX_ADDR, "reply dst is %u, expected %u", dst, LINUX_ADDR);

    return true;
}

/* Compares ignoring the trailing newline the firmware appends. */
static bool reply_is(const char *reply, const char *expected)
{
    size_t n = strlen(reply);

    while (n > 0 && (reply[n - 1] == '\n' || reply[n - 1] == '\r')) {
        n--;
    }

    return n == strlen(expected) && memcmp(reply, expected, n) == 0;
}

/* ------------------------------------------------------------------------- */
/* Tests                                                                      */
/* ------------------------------------------------------------------------- */

static void test_ring_geometry(void)
{
    printf("ring geometry\n");

    /* The firmware and Linux must agree on where the used ring starts, or
     * every message silently lands in the wrong place. */
    uint32_t used = linux_vring_used_offset(VRING0_ADDR, VRING_NUM, VRING_ALIGN);

    CHECK(used == VRING0_ADDR + 304, "used ring at 0x%x, expected 0x%x", used,
          (unsigned)(VRING0_ADDR + 304));

    /* vring_size(16, 16) = 304 + 6 + 16*8 = 438, comfortably inside 4 KiB. */
    uint32_t total = (used - VRING0_ADDR) + 6U + VRING_NUM * 8U;
    CHECK(total == 438, "vring_size is %u, expected 438", total);
    CHECK(total <= 0x1000, "vring does not fit in its 4 KiB carveout");

    CHECK(sizeof(struct rpmsg_hdr) == 16, "rpmsg_hdr is %zu bytes",
          sizeof(struct rpmsg_hdr));
    CHECK(sizeof(struct rpmsg_ns_msg) == 40, "rpmsg_ns_msg is %zu bytes",
          sizeof(struct rpmsg_ns_msg));
}

static void test_announce(void)
{
    char reply[BUF_SIZE];
    uint32_t src = 0;
    uint32_t dst = 0;
    struct rpmsg_ns_msg ns;

    printf("name service announcement\n");

    sim_reset();
    CHECK(rpmsg_init(VRING0_ADDR, VRING1_ADDR, VRING_NUM, VRING_ALIGN,
                     command_handle),
          "rpmsg_init failed");
    command_init();

    CHECK(rpmsg_announce(BOARD_RPMSG_ENDPOINT_NAME), "announce failed");
    CHECK(sim_ipcc.notify_count[0] == 1, "expected one kick on channel 0, got %u",
          sim_ipcc.notify_count[0]);

    CHECK(drv_recv(reply, sizeof(reply), &src, &dst), "no announcement arrived");
    CHECK(dst == RPMSG_NS_ADDR, "announcement dst is %u, expected %u", dst,
          RPMSG_NS_ADDR);
    CHECK(src == RPMSG_LOCAL_ADDR, "announcement src is %u, expected %u", src,
          RPMSG_LOCAL_ADDR);

    memcpy(&ns, reply, sizeof(ns));
    CHECK(strcmp(ns.name, BOARD_RPMSG_ENDPOINT_NAME) == 0,
          "announced name is \"%s\", expected \"%s\"", ns.name,
          BOARD_RPMSG_ENDPOINT_NAME);
    CHECK(ns.addr == RPMSG_LOCAL_ADDR, "announced address is %u, expected %u",
          ns.addr, RPMSG_LOCAL_ADDR);
    CHECK(ns.flags == RPMSG_NS_CREATE, "announced flags are %u, expected %u",
          ns.flags, RPMSG_NS_CREATE);
}

static void test_commands(void)
{
    char reply[BUF_SIZE];

    printf("command service\n");

    CHECK(round_trip("ping\n", reply, sizeof(reply)), "no reply to ping");
    CHECK(reply_is(reply, "pong"), "ping replied \"%s\"", reply);

    CHECK(round_trip("led on\n", reply, sizeof(reply)), "no reply to led on");
    CHECK(reply_is(reply, "ok led=1"), "led on replied \"%s\"", reply);
    CHECK(sim_gpio.level == true, "LED should be on");
    CHECK(sim_gpio.bank == BOARD_LED_BANK && sim_gpio.pin == BOARD_LED_PIN,
          "firmware drove bank %u pin %u, expected %u/%u", sim_gpio.bank,
          sim_gpio.pin, BOARD_LED_BANK, BOARD_LED_PIN);

    CHECK(round_trip("led off\n", reply, sizeof(reply)), "no reply to led off");
    CHECK(reply_is(reply, "ok led=0"), "led off replied \"%s\"", reply);
    CHECK(sim_gpio.level == false, "LED should be off");

    CHECK(round_trip("led toggle\n", reply, sizeof(reply)), "no reply to toggle");
    CHECK(reply_is(reply, "ok led=1"), "led toggle replied \"%s\"", reply);
    CHECK(sim_gpio.level == true, "LED should be on after toggle");

    CHECK(round_trip("gpio rd\n", reply, sizeof(reply)), "no reply to gpio rd");
    CHECK(reply_is(reply, "ok gpio=1"), "gpio rd replied \"%s\"", reply);

    /* Extra whitespace and a CRLF line ending, as a serial terminal sends. */
    CHECK(round_trip("  led   off  \r\n", reply, sizeof(reply)),
          "no reply to padded command");
    CHECK(reply_is(reply, "ok led=0"), "padded command replied \"%s\"", reply);

    CHECK(round_trip("help\n", reply, sizeof(reply)), "no reply to help");
    CHECK(strstr(reply, "blink") != NULL, "help output looks wrong: \"%s\"",
          reply);
}

static void test_bad_input(void)
{
    char reply[BUF_SIZE];

    printf("malformed input\n");

    CHECK(round_trip("bogus\n", reply, sizeof(reply)), "no reply to bogus");
    CHECK(strncmp(reply, "err:", 4) == 0, "bogus replied \"%s\"", reply);

    CHECK(round_trip("led\n", reply, sizeof(reply)), "no reply to bare led");
    CHECK(strncmp(reply, "err:", 4) == 0, "bare led replied \"%s\"", reply);

    CHECK(round_trip("blink abc\n", reply, sizeof(reply)),
          "no reply to non-numeric blink");
    CHECK(strncmp(reply, "err:", 4) == 0, "blink abc replied \"%s\"", reply);

    /* A bare newline should be silently ignored, not answered. */
    drv_send(LINUX_ADDR, RPMSG_LOCAL_ADDR, "\n");
    rpmsg_poll();
    drv_reclaim_svq();
    CHECK(!drv_recv(reply, sizeof(reply), NULL, NULL),
          "empty command produced a reply: \"%s\"", reply);
}

static void test_blink(void)
{
    char reply[BUF_SIZE];
    uint32_t writes_before;

    printf("autonomous blink\n");

    CHECK(round_trip("led off\n", reply, sizeof(reply)), "no reply");
    CHECK(round_trip("blink 100\n", reply, sizeof(reply)), "no reply to blink");
    CHECK(reply_is(reply, "ok blink=100ms"), "blink replied \"%s\"", reply);

    writes_before = sim_gpio.writes;
    for (int i = 0; i < 5; i++) {
        sim_advance_ms(100);
        command_tick();
    }
    CHECK(sim_gpio.writes == writes_before + 5,
          "expected 5 toggles, saw %u", sim_gpio.writes - writes_before);

    /* Below the period, nothing should happen. */
    writes_before = sim_gpio.writes;
    sim_advance_ms(50);
    command_tick();
    CHECK(sim_gpio.writes == writes_before, "toggled before the period elapsed");

    CHECK(round_trip("blink 0\n", reply, sizeof(reply)), "no reply to blink 0");
    CHECK(reply_is(reply, "ok blink=off"), "blink 0 replied \"%s\"", reply);

    writes_before = sim_gpio.writes;
    for (int i = 0; i < 5; i++) {
        sim_advance_ms(1000);
        command_tick();
    }
    CHECK(sim_gpio.writes == writes_before, "still blinking after blink 0");

    /* An explicit led command must cancel blinking too. */
    CHECK(round_trip("blink 10\n", reply, sizeof(reply)), "no reply");
    CHECK(round_trip("led on\n", reply, sizeof(reply)), "no reply");
    writes_before = sim_gpio.writes;
    sim_advance_ms(1000);
    command_tick();
    CHECK(sim_gpio.writes == writes_before, "led on did not cancel blinking");
}

static void test_index_wrap(void)
{
    char reply[BUF_SIZE];

    printf("index wrapping over %d messages\n", VRING_NUM * 4);

    /* Four times around both rings, which also takes avail->idx and used->idx
     * well past the ring size. */
    for (int i = 0; i < VRING_NUM * 4; i++) {
        CHECK(round_trip("ping\n", reply, sizeof(reply)),
              "no reply on iteration %d", i);
        if (!reply_is(reply, "pong")) {
            CHECK(false, "iteration %d replied \"%s\"", i, reply);
            break;
        }
    }

    CHECK(rvq.avail_idx > VRING_NUM, "avail index did not wrap (%u)",
          rvq.avail_idx);
}

static void test_tx_exhaustion(void)
{
    char reply[BUF_SIZE];
    unsigned int sent = 0;

    printf("TX buffer exhaustion and recovery\n");

    sim_reset();
    CHECK(rpmsg_init(VRING0_ADDR, VRING1_ADDR, VRING_NUM, VRING_ALIGN,
                     command_handle),
          "rpmsg_init failed");
    command_init();

    /* Send without ever draining the used ring, so the firmware runs out of
     * TX descriptors. It must fail cleanly rather than corrupt the ring. */
    while (rpmsg_send_str(LINUX_ADDR, "x") && sent < 100) {
        sent++;
    }

    CHECK(sent == VRING_NUM, "expected %d sends before exhaustion, got %u",
          VRING_NUM, sent);
    CHECK(!rpmsg_send_str(LINUX_ADDR, "x"),
          "send succeeded with no buffers left");

    /* Drain and recycle, exactly as rpmsg_recv_done() would. */
    for (unsigned int i = 0; i < sent; i++) {
        CHECK(drv_recv(reply, sizeof(reply), NULL, NULL),
              "message %u went missing", i);
        CHECK(reply_is(reply, "x"), "message %u is \"%s\"", i, reply);
    }

    CHECK(rpmsg_send_str(LINUX_ADDR, "recovered"),
          "send still failing after the ring was replenished");
    CHECK(drv_recv(reply, sizeof(reply), NULL, NULL), "no recovery message");
    CHECK(reply_is(reply, "recovered"), "recovery message is \"%s\"", reply);
}

static void test_oversized_payload(void)
{
    char big[BUF_SIZE * 2];
    char reply[BUF_SIZE];

    printf("oversized payload is truncated, not overflowed\n");

    sim_reset();
    CHECK(rpmsg_init(VRING0_ADDR, VRING1_ADDR, VRING_NUM, VRING_ALIGN,
                     command_handle),
          "rpmsg_init failed");
    command_init();

    memset(big, 'A', sizeof(big) - 1);
    big[sizeof(big) - 1] = '\0';

    CHECK(rpmsg_send_str(LINUX_ADDR, big), "oversized send was rejected");
    CHECK(drv_recv(reply, sizeof(reply), NULL, NULL), "nothing arrived");
    CHECK(strlen(reply) == BUF_SIZE - sizeof(struct rpmsg_hdr),
          "payload is %zu bytes, expected %zu", strlen(reply),
          BUF_SIZE - sizeof(struct rpmsg_hdr));
}

static void test_bad_vring_address(void)
{
    printf("implausible vring addresses are rejected\n");

    CHECK(!rpmsg_init(0, VRING1_ADDR, VRING_NUM, VRING_ALIGN, command_handle),
          "a null vring address was accepted");
    CHECK(!rpmsg_init(0xFFFFFFFFU, VRING1_ADDR, VRING_NUM, VRING_ALIGN,
                      command_handle),
          "FW_RSC_ADDR_ANY was accepted as a vring address");
    CHECK(!rpmsg_init(VRING0_ADDR, 0x20000000U, VRING_NUM, VRING_ALIGN,
                      command_handle),
          "an out-of-range vring address was accepted");
}

int main(int argc, char **argv)
{
    void *mapped;

    sim_trace_verbose = (argc > 1 && strcmp(argv[1], "-v") == 0);

    /*
     * Map the shared region at its real address. The firmware stores vring and
     * buffer pointers as 32-bit device addresses, so the simulation has to use
     * addresses that survive that truncation, and rpmsg_init() range-checks
     * them against the MCU SRAM window.
     */
    mapped = mmap((void *)(uintptr_t)SHARED_BASE, SHARED_SIZE,
                  PROT_READ | PROT_WRITE,
                  MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);

    if (mapped != (void *)(uintptr_t)SHARED_BASE) {
        perror("mmap");
        fprintf(stderr,
                "could not map the shared region at 0x%lx; if vm.mmap_min_addr "
                "is very high this test cannot run here\n",
                SHARED_BASE);
        return 77; /* conventional "skipped" exit code */
    }

    printf("M4 firmware simulation test\n\n");

    test_ring_geometry();
    test_announce();
    test_commands();
    test_bad_input();
    test_blink();
    test_index_wrap();
    test_tx_exhaustion();
    test_oversized_payload();
    test_bad_vring_address();

    printf("\n%d checks, %d failure(s)\n", checks, failures);

    return failures == 0 ? 0 : 1;
}
