# Odyssey-STM32MP157C 40-pin header: who owns what

Everything below was derived from Seeed's published pinout image for the
40-pin header, cross-checked against the upstream device tree:

- `arch/arm/boot/dts/st/stm32mp157c-odyssey.dts`
- `arch/arm/boot/dts/st/stm32mp157c-odyssey-som.dtsi`
- `arch/arm/boot/dts/st/stm32mp15-pinctrl.dtsi`

A pin only counts as "claimed" if a pinctrl group naming it is referenced by a
node whose `status` is `okay`. A group that exists in `stm32mp15-pinctrl.dtsi`
but is never referenced by an enabled node claims nothing at runtime.

## Result

**Of the 26 GPIOs broken out on the header, Linux claims exactly two.**

| Header pin | GPIO | Claimed by | Why it matters |
|---|---|---|---|
| 15 | PB2 | `uart4_pins_a`, `&uart4` okay | The Linux serial console RX. **Never touch.** |
| 27 | PF15 | `i2c1_pins_a`, `&i2c1` okay | I2C1_SDA. Free it with `&i2c1 { status = "disabled"; }`. |

Everything else is available to the M4 with **no device tree change at all**.

## Full map

Odd-numbered pins are one row, even the other. "AF" lists the alternate
functions reachable on the header.

| Pin | Signal | GPIO | Status | Notes |
|---|---|---|---|---|
| 1 | 3.3V | — | power | |
| 2 | 5V | — | power | |
| 3 | I2C4_SDA | PH12 | free | I2C4 is on APB5 and TF-A firewalls it in ETZPC. Avoid. |
| 4 | 5V | — | power | |
| 5 | I2C4_SCL | PB8 | free | same caveat as pin 3 |
| 6 | GND | — | ground | |
| 7 | GPIO | PA14 | free | **= JTCK/SWCLK.** Using it as GPIO costs you SWD. |
| 8 | UART_TX | PF5 | free | USART2_TX, AF7 |
| 9 | GND | — | ground | |
| 10 | UART_RX | PD6 | free | USART2_RX, AF7 |
| 11 | GPIO | PD4 | free | |
| 12 | I2S2_CK | PB10 | free | SPI2_SCK, AF5 |
| 13 | GPIO | PE10 | free | GND on adjacent pin 14 |
| 14 | GND | — | ground | |
| 15 | UART4_RX | PB2 | **CLAIMED** | Linux console. Do not use. |
| 16 | GPIO | PC0 | free | |
| 17 | 3.3V | — | power | |
| 18 | GPIO | PE7 | free | UART7_RX, AF7 |
| 19 | SPI5_MOSI | PF9 | free | AF5, confirmed in the dtsi |
| 20 | GND | — | ground | |
| 21 | SPI5_MISO | PH7 | free | AF5 from the datasheet AF table |
| 22 | GPIO | PE8 | free | UART7_TX, AF7 |
| 23 | SPI5_CLK | PH6 | free | AF5; also TIM12_CH1 on AF2 — pick one |
| 24 | SPI5_CS | PF6 | free | AF5; also UART7_RX on AF7 |
| 25 | GND | — | ground | |
| 26 | GPIO | PF3 | free | |
| 27 | I2C1_SDA | PF15 | **CLAIMED** | held by `&i2c1` |
| 28 | I2C1_SCL | PF14 | free | AF5. See the mainline oddity below. |
| 29 | GPIO | PA3 | free | TIM2_CH4, AF1 |
| 30 | GND | — | ground | |
| 31 | GPIO | PE14 | free | |
| 32 | GPIO | PD14 | free | TIM4_CH3, AF2 |
| 33 | GPIO | PD15 | free | TIM4_CH4, AF2; GND on adjacent pin 34 |
| 34 | GND | — | ground | |
| 35 | I2S2_WS | PB12 | free | SPI2_NSS, AF5 |
| 36 | GPIO | PE15 | free | |
| 37 | GPIO | **PE9** | free | **used by this firmware.** TIM1_CH1 on AF1. |
| 38 | I2S2_SDI | PI2 | free | SPI2_MISO, AF5 |
| 39 | GND | — | ground | the ground pin for the LED on pin 37 |
| 40 | I2S2_SDO | PC3 | free | SPI2_MOSI, AF5 from the datasheet AF table |

## Why PE9 (pin 37)

- Unclaimed, so Phase 1 needs no device tree change whatsoever.
- **GND is on pin 39, physically adjacent** at the end of the same row, so an
  LED and resistor clip straight on with no jumper wires crossing the header.
- It is TIM1_CH1 on AF1, so the same pin can later be switched to hardware PWM
  for a dimmable LED without rewiring anything.
- It leaves PG3 and its heartbeat trigger completely alone.

Equally valid alternates, all free and all with an adjacent ground:

| GPIO | Header pin | Adjacent GND |
|---|---|---|
| PE10 | 13 | 14 |
| PD15 | 33 | 34 |
| PE15 | 36 | 34 |
| PC3 | 40 | 39 |

Change `BOARD_LED_BANK` / `BOARD_LED_PIN` in `include/board.h` to move.

## The mainline I2C1 oddity

The carrier routes **PF14** to header pin 28 as I2C1_SCL, but upstream's
`i2c1_pins_a` group muxes **PD12**:

```dts
i2c1_pins_a: i2c1-0 {
	pins {
		pinmux = <STM32_PINMUX('D', 12, AF5)>, /* I2C1_SCL */
			 <STM32_PINMUX('F', 15, AF5)>; /* I2C1_SDA */
	};
};
```

So mainline Linux drives SCL on a pin that is not on the header, while holding
PF15, which is. The header's I2C1 bus is effectively half-wired upstream. If the
M4 takes I2C1 it should drive PF14 + PF15 and Linux must release the controller
with `&i2c1 { status = "disabled"; }`.

## Deliberately excluded

| Resource | Why |
|---|---|
| PG3 | The on-SoM heartbeat LED. Left to Linux on purpose. |
| UART4, PB2, PG11 | The Linux serial console. |
| PA14 (pin 7) | JTCK/SWCLK; taking it costs SWD debug. |
| I2C4 (pins 3, 5) | APB5; TF-A programs its ETZPC DECPROT, so non-secure M4 access may be refused. |
| I2C2 (PH4/PH5) | The STPMIC1 power management IC. |
| GPIOZ | TF-A/SCMI managed. |
| SPI6, I2C6, USART1 | APB5, secure-assignable. |
| SDMMC1/2, ETH RGMII | eMMC/SD and Ethernet. |

## Reproducing this table

The claimed/free split was produced by parsing the device tree rather than by
reading it by eye:

1. Fetch the three sources listed at the top. `raw.githubusercontent.com` rate
   limits aggressively; `git.kernel.org` does not:

   ```sh
   base=https://git.kernel.org/pub/scm/linux/kernel/git/torvalds/linux.git/plain
   dts=arch/arm/boot/dts/st
   curl -o odyssey.dts   "$base/$dts/stm32mp157c-odyssey.dts"
   curl -o som.dtsi      "$base/$dts/stm32mp157c-odyssey-som.dtsi"
   curl -o pinctrl.dtsi  "$base/$dts/stm32mp15-pinctrl.dtsi"
   ```

2. From the board files, collect every node with `status = "okay"` and the
   `pinctrl-N` phandles it references.
3. From `stm32mp15-pinctrl.dtsi`, expand each referenced group into its
   `STM32_PINMUX('<bank>', <pin>, <af>)` entries.
4. Intersect that pin set with the header map above.

Step 4 is what produced the two-pin answer. Re-run it if you change the device
tree, enable another node, or move to a different kernel version.
