/*
 * Cortex-M4 startup: vector table, reset handler and fault handlers.
 *
 * The M4 on STM32MP15 comes out of reset with VTOR == 0, so the vector table
 * must be the first thing in RETRAM. The linker script guarantees that by
 * placing .isr_vector at ORIGIN(RETRAM).
 *
 * The table has 16 system exception entries plus 150 external interrupts,
 * so 166 words = 0x298 bytes.
 */

#include "board.h"
#include "stm32mp1.h"
#include "trace.h"

#include <inttypes.h>
#include <stdint.h>

/* Symbols provided by the linker script. */
extern uint32_t __data_load__;
extern uint32_t __data_start__;
extern uint32_t __data_end__;
extern uint32_t __bss_start__;
extern uint32_t __bss_end__;
extern uint32_t __stack_top__;

extern void (*__preinit_array_start[])(void);
extern void (*__preinit_array_end[])(void);
extern void (*__init_array_start[])(void);
extern void (*__init_array_end[])(void);

extern int main(void);

void Reset_Handler(void);
void Default_Handler(void);
void HardFault_Handler(void);

/* Defined in ipcc.c. Weakly aliased here so this file links standalone too. */
void IPCC_RX1_IRQHandler(void);
void IPCC_TX1_IRQHandler(void);

__attribute__((weak, alias("Default_Handler"))) void NMI_Handler(void);
__attribute__((weak, alias("Default_Handler"))) void MemManage_Handler(void);
__attribute__((weak, alias("Default_Handler"))) void BusFault_Handler(void);
__attribute__((weak, alias("Default_Handler"))) void UsageFault_Handler(void);
__attribute__((weak, alias("Default_Handler"))) void SVC_Handler(void);
__attribute__((weak, alias("Default_Handler"))) void DebugMon_Handler(void);
__attribute__((weak, alias("Default_Handler"))) void PendSV_Handler(void);
__attribute__((weak, alias("Default_Handler"))) void SysTick_Handler(void);
__attribute__((weak, alias("Default_Handler"))) void IPCC_RX1_IRQHandler(void);
__attribute__((weak, alias("Default_Handler"))) void IPCC_TX1_IRQHandler(void);

typedef void (*isr_t)(void);

/*
 * Filling 150 external vectors with Default_Handler without listing them one by
 * one. Designated initialisers would leave the gaps as NULL, and a stray
 * interrupt vectoring to address 0 is far harder to diagnose than one that
 * lands in Default_Handler.
 */
#define D1  Default_Handler
#define D2  D1, D1
#define D4  D2, D2
#define D8  D4, D4
#define D16 D8, D8
#define D32 D16, D16
#define D64 D32, D32

__attribute__((section(".isr_vector"), used))
const isr_t g_vector_table[16 + NVIC_NUM_IRQS] = {
    (isr_t)(uintptr_t)&__stack_top__, /* 0  Initial MSP                    */
    Reset_Handler,                    /* 1  Reset                          */
    NMI_Handler,                      /* 2  NMI                            */
    HardFault_Handler,                /* 3  Hard fault                     */
    MemManage_Handler,                /* 4  MPU fault                      */
    BusFault_Handler,                 /* 5  Bus fault                      */
    UsageFault_Handler,               /* 6  Usage fault                    */
    0, 0, 0, 0,                       /* 7-10 Reserved                     */
    SVC_Handler,                      /* 11 SVCall                         */
    DebugMon_Handler,                 /* 12 Debug monitor                  */
    0,                                /* 13 Reserved                       */
    PendSV_Handler,                   /* 14 PendSV                         */
    SysTick_Handler,                  /* 15 SysTick                        */

    /* External interrupts 0..102 */
    D64, D32, D4, D2, D1,

    IPCC_RX1_IRQHandler, /* 103 - IPCC RX occupied, M4 side (processor 2) */
    IPCC_TX1_IRQHandler, /* 104 - IPCC TX free,     M4 side (processor 2) */

    /* External interrupts 105..149 */
    D32, D8, D4, D1,
};

/* ------------------------------------------------------------------------- */

static void enable_fpu(void)
{
    /* Full access to CP10 and CP11. The build uses -mfloat-abi=hard, so this
     * must happen before any code that might touch a floating point register. */
    SCB_CPACR |= (0x3UL << 20) | (0x3UL << 22);
    dsb();
    isb();
}

__attribute__((used)) void Reset_Handler(void)
{
    uint32_t *src;
    uint32_t *dst;

    enable_fpu();

    /* Copy .data from its load address in RETRAM to MCU SRAM. Doing this on
     * every reset means the A7 can stop and restart the M4 without re-uploading
     * the ELF and still get a clean initial state. */
    src = &__data_load__;
    for (dst = &__data_start__; dst < &__data_end__;) {
        *dst++ = *src++;
    }

    for (dst = &__bss_start__; dst < &__bss_end__;) {
        *dst++ = 0;
    }

    /* Enable the configurable fault handlers so a bad access reports as a
     * MemManage/BusFault/UsageFault rather than escalating straight to a hard
     * fault with no useful status. */
    SCB_SHCSR |= SCB_SHCSR_USGFAULTENA | SCB_SHCSR_BUSFAULTENA |
                 SCB_SHCSR_MEMFAULTENA;

    dsb();
    isb();

    for (void (**fn)(void) = __preinit_array_start; fn < __preinit_array_end; fn++) {
        (*fn)();
    }
    for (void (**fn)(void) = __init_array_start; fn < __init_array_end; fn++) {
        (*fn)();
    }

    (void)main();

    /* main() is not expected to return. If it does, park rather than run off
     * the end of the image. */
    for (;;) {
        wfi();
    }
}

void Default_Handler(void)
{
    uint32_t ipsr;

    __asm__ volatile("mrs %0, ipsr" : "=r"(ipsr));

    trace_printf("\n*** unhandled exception, IPSR=%" PRIu32 " ***\n", ipsr);

    for (;;) {
        wfi();
    }
}

/* ------------------------------------------------------------------------- */

struct exception_frame {
    uint32_t r0;
    uint32_t r1;
    uint32_t r2;
    uint32_t r3;
    uint32_t r12;
    uint32_t lr;
    uint32_t pc;
    uint32_t psr;
};

/* Not static: HardFault_Handler branches to it from inline assembly, which needs
 * the exact symbol name to survive optimisation. */
__attribute__((used))
void hardfault_report(const struct exception_frame *frame);

void hardfault_report(const struct exception_frame *frame)
{
    trace_printf("\n*** HARD FAULT ***\n");
    trace_printf("  pc=%p lr=%p psr=%08" PRIx32 "\n", (void *)(uintptr_t)frame->pc,
                 (void *)(uintptr_t)frame->lr, frame->psr);
    trace_printf("  r0=%08" PRIx32 " r1=%08" PRIx32 " r2=%08" PRIx32 " r3=%08" PRIx32 " r12=%08" PRIx32 "\n", frame->r0,
                 frame->r1, frame->r2, frame->r3, frame->r12);
    trace_printf("  hfsr=%08" PRIx32 " cfsr=%08" PRIx32 " mmfar=%08" PRIx32 " bfar=%08" PRIx32 "\n",
                 REG32(SCB_BASE + 0x2C), REG32(SCB_BASE + 0x28),
                 REG32(SCB_BASE + 0x34), REG32(SCB_BASE + 0x38));

    for (;;) {
        wfi();
    }
}

/*
 * Pick the stack the exception was taken from (EXC_RETURN bit 2 selects PSP)
 * and hand the stacked frame to the C reporter.
 */
__attribute__((naked)) void HardFault_Handler(void)
{
    __asm__ volatile("tst lr, #4            \n"
                     "ite eq                \n"
                     "mrseq r0, msp         \n"
                     "mrsne r0, psp         \n"
                     "b hardfault_report    \n");
}
