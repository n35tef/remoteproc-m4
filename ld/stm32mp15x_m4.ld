/*
 * Linker script for the STM32MP15x Cortex-M4 coprocessor, loaded by the Linux
 * remoteproc driver (st,stm32mp1-m4).
 *
 * All addresses below are in the *M4* address space. The stm32_rproc driver
 * translates them using the "dma-ranges" property of the mlahb bus node that
 * parents m4_rproc in stm32mp151.dtsi:
 *
 *   M4 0x00000000 -> A7 0x38000000  (RETRAM,   64 KiB)
 *   M4 0x10000000 -> A7 0x10000000  (MCU SRAM, 384 KiB window)
 *   M4 0x30000000 -> A7 0x30000000  (MCU SRAM, system bus alias)
 *
 * The M4 boots with VTOR == 0, so the vector table must be first in RETRAM.
 *
 * SRAM3 at 0x10040000 is deliberately NOT described here: it is carved out by
 * the device tree (vdev0vring0 / vdev0vring1 / vdev0buffer) and owned by Linux.
 * The firmware learns those addresses at runtime from the resource table.
 */

ENTRY(Reset_Handler)

_min_stack_size = 0x2000; /* 8 KiB */
_min_heap_size  = 0x0400; /* 1 KiB; only the few libc bits we touch use it */

MEMORY
{
    RETRAM  (rwx) : ORIGIN = 0x00000000, LENGTH = 64K
    MCUSRAM (rwx) : ORIGIN = 0x10000000, LENGTH = 256K
}

SECTIONS
{
    .isr_vector :
    {
        KEEP(*(.isr_vector))
        . = ALIGN(4);
    } > RETRAM

    /*
     * remoteproc locates the resource table by looking up the ".resource_table"
     * *section* header and matching its sh_addr against a loaded segment, so
     * the VMA and the LMA must be identical. Keeping it in RETRAM alongside the
     * code satisfies that. Linux writes into this table (vring device
     * addresses, virtio status), so all reads of it must be volatile.
     */
    .resource_table :
    {
        . = ALIGN(4);
        KEEP(*(.resource_table))
        . = ALIGN(4);
    } > RETRAM

    .text :
    {
        . = ALIGN(4);
        *(.text)
        *(.text*)
        *(.glue_7)
        *(.glue_7t)
        *(.eh_frame)
        . = ALIGN(4);
    } > RETRAM

    .rodata :
    {
        . = ALIGN(4);
        *(.rodata)
        *(.rodata*)
        . = ALIGN(4);
    } > RETRAM

    .ARM.extab : { *(.ARM.extab* .gnu.linkonce.armextab.*) } > RETRAM

    .ARM :
    {
        __exidx_start = .;
        *(.ARM.exidx*)
        __exidx_end = .;
    } > RETRAM

    .preinit_array :
    {
        PROVIDE_HIDDEN(__preinit_array_start = .);
        KEEP(*(.preinit_array*))
        PROVIDE_HIDDEN(__preinit_array_end = .);
    } > RETRAM

    .init_array :
    {
        PROVIDE_HIDDEN(__init_array_start = .);
        KEEP(*(SORT(.init_array.*)))
        KEEP(*(.init_array*))
        PROVIDE_HIDDEN(__init_array_end = .);
    } > RETRAM

    .fini_array :
    {
        PROVIDE_HIDDEN(__fini_array_start = .);
        KEEP(*(SORT(.fini_array.*)))
        KEEP(*(.fini_array*))
        PROVIDE_HIDDEN(__fini_array_end = .);
    } > RETRAM

    . = ALIGN(4);
    __data_load__ = .;

    /*
     * Initialised data is stored in RETRAM and copied to MCU SRAM by
     * Reset_Handler, so stopping and restarting the M4 without re-uploading the
     * ELF still gives a clean initial state.
     */
    .data : AT(__data_load__)
    {
        . = ALIGN(4);
        __data_start__ = .;
        *(.data)
        *(.data*)
        . = ALIGN(4);
        __data_end__ = .;
    } > MCUSRAM

    .bss (NOLOAD) :
    {
        . = ALIGN(4);
        __bss_start__ = .;
        *(.bss)
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        __bss_end__ = .;
    } > MCUSRAM

    /* Trace buffer exposed to Linux through the RSC_TRACE resource entry. */
    .trace_buffer (NOLOAD) :
    {
        . = ALIGN(8);
        __trace_buffer_start__ = .;
        KEEP(*(.trace_buffer))
        __trace_buffer_end__ = .;
    } > MCUSRAM

    .heap (NOLOAD) :
    {
        . = ALIGN(8);
        __heap_start__ = .;
        . = . + _min_heap_size;
        . = ALIGN(8);
        __heap_end__ = .;
    } > MCUSRAM

    .stack (NOLOAD) :
    {
        . = ALIGN(8);
        __stack_limit__ = .;
        . = . + _min_stack_size;
        . = ALIGN(8);
        __stack_top__ = .;
    } > MCUSRAM

    /DISCARD/ :
    {
        *(.comment)
        *(.note.*)
        *(.ARM.attributes)
    }

    ASSERT(__stack_top__ <= ORIGIN(MCUSRAM) + LENGTH(MCUSRAM),
           "MCUSRAM overflow: data + bss + trace + heap + stack do not fit")
    ASSERT(__data_load__ + (__data_end__ - __data_start__) <= ORIGIN(RETRAM) + LENGTH(RETRAM),
           "RETRAM overflow: code + rodata + .data initialisers do not fit")
}
