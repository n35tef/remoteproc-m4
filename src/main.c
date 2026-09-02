/*
 * Bare-metal Cortex-M4 firmware for the Seeed Odyssey-STM32MP157C.
 *
 * Loaded and started by the Linux remoteproc driver on the Cortex-A7. Brings up
 * a virtio/RPMsg channel to Linux userspace and owns one GPIO pin outright,
 * driving an externally wired LED on 40-pin header pin 37 (PE9).
 *
 * The on-SoM heartbeat LED (PG3) is left entirely to Linux.
 */

#include "board.h"
#include "command.h"
#include "gpio.h"
#include "ipcc.h"
#include "resource_table.h"
#include "rpmsg.h"
#include "stm32mp1.h"
#include "system.h"
#include "trace.h"

#include <inttypes.h>
#include <stdbool.h>

/* Give up waiting for the virtio handshake after this long and say so, rather
 * than sitting silently in a loop forever. */
#define VIRTIO_HANDSHAKE_TIMEOUT_MS 10000U

static const struct gpio_pin led_pin = {
    .bank = BOARD_LED_BANK,
    .pin = BOARD_LED_PIN,
};

/*
 * Three quick blinks before RPMsg is up. This separates "the ELF loaded and the
 * M4 is executing" from "the virtio handshake completed", which are the two
 * things that fail independently during bring-up.
 */
static void startup_blink(void)
{
    for (int i = 0; i < 3; i++) {
        gpio_write(led_pin, BOARD_LED_ACTIVE_LOW ? false : true);
        delay_ms(80);
        gpio_write(led_pin, BOARD_LED_ACTIVE_LOW ? true : false);
        delay_ms(120);
    }
}

static bool wait_for_driver_ok(void)
{
    uint32_t start = millis();

    trace_printf("virtio: waiting for DRIVER_OK...\n");

    for (;;) {
        uint8_t status;

        dmb();
        status = resource_table.vdev.status;

        if ((status & VIRTIO_CONFIG_STATUS_FAILED) != 0U) {
            trace_printf("virtio: driver reported FAILED (status=%02x)\n",
                         status);
            return false;
        }

        if ((status & VIRTIO_CONFIG_STATUS_DRIVER_OK) != 0U) {
            trace_printf("virtio: DRIVER_OK (status=%02x, gfeatures=%08" PRIx32 ")\n",
                         status, resource_table.vdev.gfeatures);
            return true;
        }

        if ((millis() - start) > VIRTIO_HANDSHAKE_TIMEOUT_MS) {
            trace_printf("virtio: timed out waiting for DRIVER_OK "
                         "(status=%02x)\n",
                         status);
            return false;
        }

        wfi();
    }
}

static uint32_t vring_addr(unsigned int index, uint32_t fallback)
{
    uint32_t da;

    dmb();
    da = resource_table.vdev.vring[index].da;

    if (da == FW_RSC_ADDR_ANY || da == 0U) {
        /*
         * Linux normally writes the allocated address back here. If it did not,
         * fall back to the device tree carveout rather than dereferencing
         * 0xFFFFFFFF.
         */
        trace_printf("virtio: vring%u address not published, using %08" PRIx32 "\n",
                     index, fallback);
        return fallback;
    }

    return da;
}

int main(void)
{
    uint32_t vring0;
    uint32_t vring1;
    uint32_t last_poll_ms;

    systick_init();
    trace_init();

    trace_printf("\n=== STM32MP157C Cortex-M4 firmware ===\n");
    trace_printf("built " __DATE__ " " __TIME__ "\n");
    trace_printf("resource table at %p\n", (void *)&resource_table);

    /* Take ownership of the GPIO first: it works with or without Linux, so it
     * is the one thing that can still prove life if virtio never comes up. */
    command_init();
    startup_blink();

    ipcc_init();
    trace_printf("ipcc: mailbox ready (CPU2 bank)\n");

    if (!wait_for_driver_ok()) {
        trace_printf("fatal: virtio handshake failed, GPIO only from here\n");
        for (;;) {
            command_tick();
            wfi();
        }
    }

    vring0 = vring_addr(0, RSC_VRING0_DA_FALLBACK);
    vring1 = vring_addr(1, RSC_VRING1_DA_FALLBACK);

    trace_printf("virtio: vring0(tx)=%08lx notifyid=%lu, vring1(rx)=%08lx "
                 "notifyid=%lu\n",
                 vring0, resource_table.vdev.vring[0].notifyid, vring1,
                 resource_table.vdev.vring[1].notifyid);

    if (!rpmsg_init(vring0, vring1, RSC_VRING_NUM, RSC_VRING_ALIGN,
                    command_handle)) {
        trace_printf("fatal: rpmsg init failed\n");
        for (;;) {
            command_tick();
            wfi();
        }
    }

    /*
     * The announcement needs a TX buffer, which Linux only publishes once the
     * rpmsg bus has finished probing. Retry rather than assume it is ready.
     */
    for (uint32_t attempt = 0; !rpmsg_announce(BOARD_RPMSG_ENDPOINT_NAME);
         attempt++) {
        if (attempt == 100U) {
            /* Ten seconds in. Say so once, then keep trying. */
            trace_printf("rpmsg: still no tx buffer for the announcement; is "
                         "CONFIG_RPMSG_VIRTIO enabled?\n");
        }
        delay_ms(100);
    }

    trace_printf("ready: try `echo help > /dev/ttyRPMSG0`\n");

    last_poll_ms = millis();

    for (;;) {
        uint32_t pending = ipcc_take_pending();
        uint32_t now = millis();

        if (pending != 0U) {
            rpmsg_poll();
        } else if ((now - last_poll_ms) >= 50U) {
            /* Belt and braces: a doorbell lost to a race cannot wedge the
             * link, it just adds up to 50 ms of latency. */
            last_poll_ms = now;
            rpmsg_poll();
        }

        command_tick();

        /* SysTick wakes us every millisecond, so this is a bounded sleep. */
        wfi();
    }
}
