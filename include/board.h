/*
 * Board configuration for the Seeed Studio Odyssey-STM32MP157C.
 *
 * Everything board-specific lives here so retargeting is a single-file edit.
 *
 * --------------------------------------------------------------------------
 * 40-pin header ownership, derived by cross-checking Seeed's published pinout
 * against every pinctrl group claimed by an enabled node in
 * stm32mp157c-odyssey.dts + stm32mp157c-odyssey-som.dtsi. See
 * docs/header-pinout.md for the full table and the derivation script.
 *
 * Of the 26 GPIOs on the header, Linux claims exactly two:
 *
 *   pin 15  PB2   UART4_RX  - the Linux serial console. NEVER touch.
 *   pin 27  PF15  I2C1_SDA  - i2c1_pins_a, &i2c1 is status = "okay".
 *
 * The other 24 are free for the M4 with no device tree change at all.
 *
 * Also note:
 *   pin 7   PA14  = JTCK/SWCLK. Using it as GPIO costs you SWD debug.
 *   PG3 (on the SoM, not the header) is the blue heartbeat LED and stays with
 *   Linux. This firmware deliberately never touches it.
 * --------------------------------------------------------------------------
 */

#ifndef BOARD_H
#define BOARD_H

#include "stm32mp1.h"

/* GPIO bank indices, matching both GPIO_BASE() and RCC_MC_AHB4ENSETR bits. */
#define GPIO_BANK_A 0
#define GPIO_BANK_B 1
#define GPIO_BANK_C 2
#define GPIO_BANK_D 3
#define GPIO_BANK_E 4
#define GPIO_BANK_F 5
#define GPIO_BANK_G 6
#define GPIO_BANK_H 7
#define GPIO_BANK_I 8

/* -------------------------------------------------------------------------
 * Phase 1: the single GPIO the M4 owns.
 *
 * PE9 == 40-pin header pin 37.
 *
 * Chosen because:
 *   - unclaimed by Linux, so Phase 1 needs zero device tree changes;
 *   - GND is on pin 39, physically adjacent in the same row at the end of the
 *     header, so an LED + resistor clips straight on;
 *   - it is TIM1_CH1 (AF1), so the same pin can later be switched to hardware
 *     PWM for a dimmable LED without rewiring anything.
 *
 * Wiring:  pin 37 (PE9) -> 220..470 ohm -> LED anode
 *          LED cathode  -> pin 39 (GND)
 * Active high, roughly 4..8 mA.
 *
 * Drop-in alternatives, all free and all with an adjacent ground pin:
 *   PE10 -> pin 13 (GND pin 14)
 *   PD15 -> pin 33 (GND pin 34)
 *   PE15 -> pin 36 (GND pin 34)
 *   PC3  -> pin 40 (GND pin 39)
 * ------------------------------------------------------------------------- */

#define BOARD_LED_BANK       GPIO_BANK_E
#define BOARD_LED_PIN        9
#define BOARD_LED_ACTIVE_LOW 0
#define BOARD_LED_HEADER_PIN 37
#define BOARD_LED_GND_PIN    39
#define BOARD_LED_NAME       "PE9 (header pin 37)"

/* Name announced over the RPMsg name service. "rpmsg-tty" makes Linux create
 * /dev/ttyRPMSG0 via the rpmsg_tty driver (needs CONFIG_RPMSG_TTY). */
#define BOARD_RPMSG_ENDPOINT_NAME "rpmsg-tty"

/* Trace buffer exposed to Linux at
 * /sys/kernel/debug/remoteproc/remoteproc0/trace0 */
#define BOARD_TRACE_BUFFER_SIZE 8192

/*
 * The M4 runs from the MCU clock, which TF-A/U-Boot has already configured
 * before the firmware is loaded. On STM32MP157 with the standard boot chain
 * that is 209 MHz. Only used to derive the millisecond tick; adjust if your
 * boot chain differs.
 */
#define BOARD_MCU_CLK_HZ 209000000UL

#endif /* BOARD_H */
