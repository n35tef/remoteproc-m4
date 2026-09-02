/*
 * Phase 2 peripheral map for the Odyssey-STM32MP157C 40-pin header.
 *
 * Nothing here is used by the Phase 1 build. It is a verified reference so that
 * enabling a peripheral is a small, well-defined change rather than another
 * round of device tree archaeology.
 *
 * Every entry was checked against:
 *   - Seeed's published 40-pin pinout (which signal is silkscreened where);
 *   - the pins actually claimed by enabled nodes in the Odyssey device tree;
 *   - stm32mp15-pinctrl.dtsi for the alternate function numbers;
 *   - arm-trusted-firmware stm32mp15_rcc.h for the RCC MC_ clock bits.
 *
 * Remember the three ownership gates:
 *   1. Device tree - Linux must not claim the pins. Noted per entry below.
 *   2. ETZPC       - no change needed for anything listed here. TF-A only
 *                    firewalls STGENC, BKPSRAM, DDRCTRL, DDRPHYC, CRYP1, HASH1,
 *                    I2C4, I2C6, IWDG1, RNG1, USART1 and SPI6.
 *   3. RCC clocks  - the M4 enables its own via the MC_ registers; Linux's MP_
 *                    gating cannot switch them off.
 */

#ifndef PERIPH_MAP_H
#define PERIPH_MAP_H

#include "stm32mp1.h"

/* -------------------------------------------------------------------------
 * SPI5 - the header's SPI. All four signals are silkscreened and free.
 * Device tree change: none (&spi5 is disabled).
 * ------------------------------------------------------------------------- */
#define PERIPH_SPI5_BASE      0x44009000UL
#define PERIPH_SPI5_CLK_REG   RCC_MC_APB2ENSETR
#define PERIPH_SPI5_CLK_BIT   BIT(10)
#define PERIPH_SPI5_SCK_BANK  GPIO_BANK_H  /* PH6, header pin 23, AF5 */
#define PERIPH_SPI5_SCK_PIN   6
#define PERIPH_SPI5_MISO_BANK GPIO_BANK_H  /* PH7, header pin 21, AF5 */
#define PERIPH_SPI5_MISO_PIN  7
#define PERIPH_SPI5_MOSI_BANK GPIO_BANK_F  /* PF9, header pin 19, AF5 */
#define PERIPH_SPI5_MOSI_PIN  9
#define PERIPH_SPI5_NSS_BANK  GPIO_BANK_F  /* PF6, header pin 24, AF5 */
#define PERIPH_SPI5_NSS_PIN   6
#define PERIPH_SPI5_AF        5

/* -------------------------------------------------------------------------
 * USART2 - the standard Raspberry-Pi-position UART on header pins 8 and 10,
 * silkscreened TX/RX. Free, and the recommended M4 console.
 * Device tree change: none (&usart2 is disabled).
 * ------------------------------------------------------------------------- */
#define PERIPH_USART2_BASE    0x4000E000UL
#define PERIPH_USART2_CLK_REG RCC_MC_APB1ENSETR
#define PERIPH_USART2_CLK_BIT BIT(14)
#define PERIPH_USART2_TX_BANK GPIO_BANK_F  /* PF5, header pin 8,  AF7 */
#define PERIPH_USART2_TX_PIN  5
#define PERIPH_USART2_RX_BANK GPIO_BANK_D  /* PD6, header pin 10, AF7 */
#define PERIPH_USART2_RX_PIN  6
#define PERIPH_USART2_AF      7

/* -------------------------------------------------------------------------
 * TIM4 - two PWM channels on adjacent header pins 32 and 33.
 * Device tree change: none (no &timers4 node on this board).
 * ------------------------------------------------------------------------- */
#define PERIPH_TIM4_BASE      0x40002000UL
#define PERIPH_TIM4_CLK_REG   RCC_MC_APB1ENSETR
#define PERIPH_TIM4_CLK_BIT   BIT(2)
#define PERIPH_TIM4_CH3_BANK  GPIO_BANK_D  /* PD14, header pin 32, AF2 */
#define PERIPH_TIM4_CH3_PIN   14
#define PERIPH_TIM4_CH4_BANK  GPIO_BANK_D  /* PD15, header pin 33, AF2 */
#define PERIPH_TIM4_CH4_PIN   15
#define PERIPH_TIM4_AF        2

/* -------------------------------------------------------------------------
 * SPI2 / I2S2 - a second SPI, also fully broken out.
 * Device tree change: none (&spi2 is disabled).
 * ------------------------------------------------------------------------- */
#define PERIPH_SPI2_BASE      0x4000B000UL
#define PERIPH_SPI2_CLK_REG   RCC_MC_APB1ENSETR
#define PERIPH_SPI2_CLK_BIT   BIT(11)
#define PERIPH_SPI2_SCK_BANK  GPIO_BANK_B  /* PB10, header pin 12, AF5 */
#define PERIPH_SPI2_SCK_PIN   10
#define PERIPH_SPI2_MISO_BANK GPIO_BANK_I  /* PI2,  header pin 38, AF5 */
#define PERIPH_SPI2_MISO_PIN  2
#define PERIPH_SPI2_MOSI_BANK GPIO_BANK_C  /* PC3,  header pin 40, AF5 */
#define PERIPH_SPI2_MOSI_PIN  3
#define PERIPH_SPI2_NSS_BANK  GPIO_BANK_B  /* PB12, header pin 35, AF5 */
#define PERIPH_SPI2_NSS_PIN   12
#define PERIPH_SPI2_AF        5

/* -------------------------------------------------------------------------
 * TIM2 - single PWM channel.
 * Device tree change: none.
 * ------------------------------------------------------------------------- */
#define PERIPH_TIM2_BASE     0x40000000UL
#define PERIPH_TIM2_CLK_REG  RCC_MC_APB1ENSETR
#define PERIPH_TIM2_CLK_BIT  BIT(0)
#define PERIPH_TIM2_CH4_BANK GPIO_BANK_A   /* PA3, header pin 29, AF1 */
#define PERIPH_TIM2_CH4_PIN  3
#define PERIPH_TIM2_AF       1

/* -------------------------------------------------------------------------
 * I2C1 - the header's I2C, on the pins Seeed silkscreens.
 *
 * Device tree change REQUIRED:  &i2c1 { status = "disabled"; };
 *
 * Note the upstream oddity: i2c1_pins_a muxes PD12 as SCL, but the carrier
 * routes PF14 to header pin 28 as I2C1_SCL. So mainline drives SCL on a pin
 * that is not on the header while holding PF15, which is. Once &i2c1 is
 * disabled, the M4 should drive PF14 + PF15.
 * ------------------------------------------------------------------------- */
#define PERIPH_I2C1_BASE     0x40012000UL
#define PERIPH_I2C1_CLK_REG  RCC_MC_APB1ENSETR
#define PERIPH_I2C1_CLK_BIT  BIT(21)
#define PERIPH_I2C1_SCL_BANK GPIO_BANK_F   /* PF14, header pin 28, AF5 */
#define PERIPH_I2C1_SCL_PIN  14
#define PERIPH_I2C1_SDA_BANK GPIO_BANK_F   /* PF15, header pin 27, AF5 */
#define PERIPH_I2C1_SDA_PIN  15
#define PERIPH_I2C1_AF       5

/*
 * Deliberately excluded:
 *
 *   I2C4 on header pins 3/5 (PH12/PB8) - sits on APB5 and TF-A programs its
 *       ETZPC DECPROT in set_etzpc_secure_configuration(), so a non-secure M4
 *       access may be refused. Use I2C1 instead.
 *   UART4, PB2, PG11 - the Linux console.
 *   I2C2 on PH4/PH5  - the STPMIC1.
 *   PA14 (header pin 7) - JTCK/SWCLK.
 *   GPIOZ, SPI6, I2C6, USART1 - APB5, TF-A-managed secure resources.
 *
 * Caveat on alternate function numbers: PH6/PH7 for SPI5 and PC3 for SPI2 come
 * from the datasheet AF table rather than stm32mp15-pinctrl.dtsi, which simply
 * defines no group using those pins. Seeed's silkscreen agrees, but confirm
 * against the datasheet before trusting them. Everything else (PF9, PF14, PB10,
 * PI2, PD14, PD15, PA3, PF5, PD6) is confirmed directly in the dtsi.
 */

#endif /* PERIPH_MAP_H */
