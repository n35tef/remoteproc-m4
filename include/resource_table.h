/*
 * Resource table: the firmware's declaration of what it needs from Linux.
 *
 * remoteproc finds this by looking up the ELF section named ".resource_table"
 * and matching the section header's sh_addr against a loaded segment, which is
 * why the linker script gives that section an identical VMA and LMA.
 *
 * Structure layout must match include/linux/remoteproc.h exactly. Linux writes
 * into this table at runtime (virtio status byte, vring device addresses and
 * notify ids), so every access from the firmware side is volatile.
 */

#ifndef RESOURCE_TABLE_H
#define RESOURCE_TABLE_H

#include <stdint.h>

/* Resource entry types (enum fw_resource_type). */
#define RSC_CARVEOUT 0
#define RSC_DEVMEM   1
#define RSC_TRACE    2
#define RSC_VDEV     3

/* "let the host pick an address" */
#define FW_RSC_ADDR_ANY 0xFFFFFFFFU

/* include/uapi/linux/virtio_ids.h */
#define VIRTIO_ID_RPMSG 7

/* include/uapi/linux/virtio_config.h */
#define VIRTIO_CONFIG_STATUS_ACK       0x01
#define VIRTIO_CONFIG_STATUS_DRIVER    0x02
#define VIRTIO_CONFIG_STATUS_DRIVER_OK 0x04
#define VIRTIO_CONFIG_FEATURES_OK      0x08
#define VIRTIO_CONFIG_STATUS_NEEDS_RESET 0x40
#define VIRTIO_CONFIG_STATUS_FAILED    0x80

/* Name service announcements are supported (drivers/rpmsg/virtio_rpmsg_bus.c). */
#define VIRTIO_RPMSG_F_NS 0

struct fw_rsc_vdev_vring {
    uint32_t da;
    uint32_t align;
    uint32_t num;
    uint32_t notifyid;
    uint32_t pa;
} __attribute__((packed));

struct fw_rsc_vdev {
    uint32_t type; /* RSC_VDEV */
    uint32_t id;
    uint32_t notifyid;
    uint32_t dfeatures;
    uint32_t gfeatures;
    uint32_t config_len;
    uint8_t status;
    uint8_t num_of_vrings;
    uint8_t reserved[2];
    struct fw_rsc_vdev_vring vring[2];
} __attribute__((packed));

struct fw_rsc_trace {
    uint32_t type; /* RSC_TRACE */
    uint32_t da;
    uint32_t len;
    uint32_t reserved;
    uint8_t name[32];
} __attribute__((packed));

#define RSC_NUM_ENTRIES 2

struct m4_resource_table {
    uint32_t ver;
    uint32_t num;
    uint32_t reserved[2];
    uint32_t offset[RSC_NUM_ENTRIES];

    struct fw_rsc_vdev vdev;
    struct fw_rsc_trace trace;
} __attribute__((packed));

/*
 * Ring size. 16 descriptors per direction matches what Linux's rpmsg bus
 * expects from the 16 KiB vdev0buffer carveout (32 buffers of 512 bytes, split
 * evenly between the two rings).
 */
#define RSC_VRING_NUM   16
#define RSC_VRING_ALIGN 16

/*
 * Fallback vring device addresses, taken from the Odyssey device tree
 * carveouts. Only used if Linux leaves da as FW_RSC_ADDR_ANY, which should not
 * happen on a mainline kernel but is cheap to guard against.
 */
#define RSC_VRING0_DA_FALLBACK 0x10040000U
#define RSC_VRING1_DA_FALLBACK 0x10041000U

extern volatile struct m4_resource_table resource_table;

/* These structures are an ABI shared with the kernel; a padding mistake would
 * show up as a silently misparsed table rather than a build failure. */
_Static_assert(sizeof(struct fw_rsc_vdev_vring) == 20,
               "fw_rsc_vdev_vring must be 20 bytes");
_Static_assert(sizeof(struct fw_rsc_vdev) == 28 + 2 * 20,
               "fw_rsc_vdev layout does not match include/linux/remoteproc.h");
_Static_assert(sizeof(struct fw_rsc_trace) == 48,
               "fw_rsc_trace must be 48 bytes");

#endif /* RESOURCE_TABLE_H */
