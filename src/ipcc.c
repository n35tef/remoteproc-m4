#include "ipcc.h"

#include "stm32mp1.h"
#include "system.h"

static volatile uint32_t rx_pending;
static volatile uint32_t rx_irq_count;

void ipcc_init(void)
{
    rx_pending = 0;
    rx_irq_count = 0;

    rcc_enable_clock(&RCC_MC_AHB3ENSETR, RCC_MC_AHB3ENSETR_IPCCEN);

    /* Start from a clean slate: mask everything, then acknowledge any channel
     * the A7 left occupied across an M4 restart. */
    IPCC_XMR(IPCC_CPU2_BASE) = 0xFFFFFFFFUL;

    for (uint32_t chan = 0; chan < IPCC_NUM_CHANNELS; chan++) {
        IPCC_XSCR(IPCC_CPU2_BASE) = IPCC_RX_BIT(chan);
    }

    /*
     * Unmask RX-occupied on the two virtqueue channels. A mask bit of 1 means
     * masked, so this clears bits 0 and 1 while leaving all TX-free interrupts
     * (bits 16..31) masked: the firmware never waits for a channel to drain.
     */
    IPCC_XMR(IPCC_CPU2_BASE) &=
        ~(IPCC_RX_BIT(IPCC_CHAN_VRING0) | IPCC_RX_BIT(IPCC_CHAN_VRING1));

    IPCC_XCR(IPCC_CPU2_BASE) |= IPCC_XCR_RXOIE;

    dsb();

    nvic_set_priority(IRQ_IPCC_RX1, 5);
    nvic_enable_irq(IRQ_IPCC_RX1);
}

void ipcc_notify(uint32_t chan)
{
    /* Make sure everything written into the shared vrings is visible to the A7
     * before the doorbell rings. */
    dsb();
    IPCC_XSCR(IPCC_CPU2_BASE) = IPCC_TX_BIT(chan);
}

uint32_t ipcc_take_pending(void)
{
    uint32_t primask = irq_save();
    uint32_t pending = rx_pending;

    rx_pending = 0;
    irq_restore(primask);

    return pending;
}

uint32_t ipcc_rx_count(void)
{
    return rx_irq_count;
}

/*
 * Vectored from the table in startup.c at external interrupt 103.
 *
 * The handler does no vring work. It records which channels fired, releases
 * them so the A7 can send again immediately, and lets the main loop do the
 * actual processing.
 */
void IPCC_RX1_IRQHandler(void)
{
    uint32_t status;
    uint32_t masked;

    rx_irq_count++;

    /* Only look at channels we have actually unmasked. */
    masked = IPCC_XMR(IPCC_CPU2_BASE) & 0xFFFFUL;
    status = IPCC_XTOYSR(IPCC_CPU1_BASE) & ~masked & 0xFFFFUL;

    for (uint32_t chan = 0; chan < IPCC_NUM_CHANNELS; chan++) {
        if ((status & IPCC_RX_BIT(chan)) == 0U) {
            continue;
        }

        rx_pending |= IPCC_RX_BIT(chan);

        /* Clear "occupied" so the A7 is free to post the next message. */
        IPCC_XSCR(IPCC_CPU2_BASE) = IPCC_RX_BIT(chan);
    }

    dsb();
}
