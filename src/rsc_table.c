#include "resource_table.h"

#include "board.h"

#include <stddef.h>

extern char __trace_buffer_start__[];

/*
 * Not const, and not in .data: the section attribute pins it into
 * .resource_table, which the linker script places in RETRAM with VMA == LMA.
 * Linux patches this structure in place once the virtio device comes up.
 *
 * "used" keeps --gc-sections from discarding it, since nothing in the firmware
 * references it before the linker runs its garbage collection.
 */
__attribute__((section(".resource_table"), used))
volatile struct m4_resource_table resource_table = {
    .ver = 1,
    .num = RSC_NUM_ENTRIES,
    .reserved = { 0, 0 },
    .offset = {
        offsetof(struct m4_resource_table, vdev),
        offsetof(struct m4_resource_table, trace),
    },

    .vdev = {
        .type = RSC_VDEV,
        .id = VIRTIO_ID_RPMSG,
        .notifyid = 0,
        /*
         * Advertise name service support so Linux creates an rpmsg channel
         * when the firmware announces its endpoint.
         */
        .dfeatures = 1U << VIRTIO_RPMSG_F_NS,
        .gfeatures = 0, /* written by Linux during feature negotiation */
        .config_len = 0,
        .status = 0,    /* written by Linux as it walks the virtio handshake */
        .num_of_vrings = 2,
        .reserved = { 0, 0 },
        .vring = {
            /*
             * vring 0 is Linux's rvq ("input"): Linux posts empty buffers here
             * and the firmware fills them. From the M4's point of view this is
             * the TX ring.
             */
            {
                .da = FW_RSC_ADDR_ANY, /* Linux fills in the real address */
                .align = RSC_VRING_ALIGN,
                .num = RSC_VRING_NUM,
                .notifyid = 0,
                .pa = 0,
            },
            /*
             * vring 1 is Linux's svq ("output"): Linux posts filled buffers
             * here. From the M4's point of view this is the RX ring.
             */
            {
                .da = FW_RSC_ADDR_ANY,
                .align = RSC_VRING_ALIGN,
                .num = RSC_VRING_NUM,
                .notifyid = 1,
                .pa = 0,
            },
        },
    },

    .trace = {
        .type = RSC_TRACE,
        .da = (uint32_t)(uintptr_t)__trace_buffer_start__,
        .len = BOARD_TRACE_BUFFER_SIZE,
        .reserved = 0,
        /* Shows up as .../remoteproc0/trace0 in debugfs. */
        .name = "m4_log",
    },
};
