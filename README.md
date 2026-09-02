# Bare-metal Cortex-M4 firmware for the Seeed Odyssey-STM32MP157C

A from-scratch firmware image for the Cortex-M4 core of the STM32MP157C, loaded
and started by Linux `remoteproc` on the Cortex-A7. It brings up a virtio/RPMsg
channel to Linux userspace and takes real ownership of a GPIO pin on the 40-pin
header.

No CMSIS, no ST HAL, no OpenAMP, no libmetal. The virtio split-ring and the
RPMsg protocol are implemented directly, about 600 lines in total, so the whole
data path is readable in one sitting.

```
Linux userspace          Linux kernel                 Cortex-M4
--------------           ------------                 ---------
echo "led on"  ->  /dev/ttyRPMSG0
                        rpmsg_tty
                        virtio_rpmsg_bus
                        remoteproc  --- vring1 --->   rpmsg_poll()
                        stm32_rproc                   command_handle()
                        IPCC ch1     -- doorbell -->  IPCC_RX1_IRQHandler()
                                                      gpio_write(PE9, 1)
                                                            |
                                                            v
                                                      LED on header pin 37
```

The on-SoM PG3 heartbeat LED is **not** touched. It keeps blinking under Linux,
which is a useful independent "the A7 is still healthy" signal while the M4
drives its own LED.

## Wiring

One resistor and one LED, straight onto the end of the header:

```
    header pin 37 (PE9) ---[ 220..470 ohm ]---|>|--- header pin 39 (GND)
                                             LED
                                          (long leg = anode,
                                           toward the resistor)
```

Pins 37 and 39 are adjacent in the same row, so nothing has to cross the header.
Active high, roughly 4–8 mA, well inside the pad's budget.

To use a different pin, edit `BOARD_LED_BANK` / `BOARD_LED_PIN` in
`include/board.h`. `docs/header-pinout.md` lists every free pin and the
alternates that also have an adjacent ground: PE10 (pin 13), PD15 (pin 33),
PE15 (pin 36), PC3 (pin 40).

## Build

Needs `arm-none-eabi-gcc` and CMake ≥ 3.16.

```sh
cmake -B build -DCMAKE_TOOLCHAIN_FILE=cmake/arm-none-eabi.cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build
cmake --build build --target check      # static ELF validation
cmake --build build --target sim-test   # host-side protocol simulation
```

`check` validates the ELF against the remoteproc contract; `sim-test` compiles
the real transport sources natively and drives them through a simulated Linux
side. Both are described under [Verification](#verification).

Output is `build/m4-rpmsg-firmware.elf`, roughly 6 KiB of RETRAM and 17 KiB of
MCU SRAM.

## Deploy and run

On the target, as root:

```sh
scripts/deploy.sh          # -> /lib/firmware/m4-rpmsg-firmware.elf
scripts/run.sh start
scripts/run.sh trace       # M4 log via debugfs
host/rpmsg_test.sh         # exercise the LED from userspace
```

Cross-building? `DEST=/mnt/rootfs/lib/firmware scripts/deploy.sh`.

Kernel requirements: `CONFIG_STM32_RPROC`, `CONFIG_RPMSG_VIRTIO` and
`CONFIG_RPMSG_TTY`. `&ipcc` and `&m4_rproc` are already `status = "okay"` in the
stock Odyssey device tree.

## Talking to it

```sh
echo "help"      > /dev/ttyRPMSG0
echo "led on"    > /dev/ttyRPMSG0
echo "blink 200" > /dev/ttyRPMSG0
cat /dev/ttyRPMSG0
```

| Command | Effect | Reply |
|---|---|---|
| `led on` | drive PE9 high | `ok led=1` |
| `led off` | drive PE9 low | `ok led=0` |
| `led toggle` | invert PE9 | `ok led=<n>` |
| `blink <ms>` | autonomous blinking on the M4; `blink 0` stops | `ok blink=<n>ms` |
| `gpio rd` | read the pad back | `ok gpio=<n>` |
| `ping` | liveness check | `pong` |
| `uptime` | milliseconds since M4 reset | `ok uptime=<n>ms` |
| `help` | list commands | the list |

Sending `led on` or `led off` cancels any blinking.

## What you should see, stage by stage

Each stage fails independently, so knowing which one you reached tells you where
to look.

| Stage | Evidence |
|---|---|
| 1. ELF loaded, M4 executing | The LED blinks **3 times quickly** at startup |
| 2. Trace buffer alive | `scripts/run.sh trace` shows the banner |
| 3. Virtio handshake done | Trace shows `virtio: DRIVER_OK` and the vring addresses |
| 4. RPMsg up | Trace shows `rpmsg: announced "rpmsg-tty"`; `/dev/ttyRPMSG0` exists |
| 5. End to end | `echo ping > /dev/ttyRPMSG0` then `cat /dev/ttyRPMSG0` gives `pong` |

A healthy trace looks like:

```
=== STM32MP157C Cortex-M4 firmware ===
built <date> <time>
resource table at 0x00000298
cmd: LED on PE9 (header pin 37), GND on header pin 39
ipcc: mailbox ready (CPU2 bank)
virtio: waiting for DRIVER_OK...
virtio: DRIVER_OK (status=07, gfeatures=00000001)
virtio: vring0(tx)=10040000 notifyid=0, vring1(rx)=10041000 notifyid=1
vq: desc=0x10040000 avail=0x10040100 used=0x10040130 num=16 avail_idx=16 chan=0
vq: desc=0x10041000 avail=0x10041100 used=0x10041130 num=16 avail_idx=0 chan=1
rpmsg: announced "rpmsg-tty" on address 1024
ready: try `echo help > /dev/ttyRPMSG0`
```

## Troubleshooting

| Symptom | Likely cause |
|---|---|
| `echo start > .../state` returns `-EINVAL` or `-ENOMEM` | A segment's `p_paddr` is outside a carveout. Run `cmake --build build --target check`. |
| Firmware "starts" but the LED never blinks | Vector table not at address 0, or the initial SP is wrong. `check` catches both. |
| Trace file missing | debugfs not mounted (`mount -t debugfs none /sys/kernel/debug`), or the `RSC_TRACE` `da` is outside a carveout. |
| Trace stops at `waiting for DRIVER_OK` | `CONFIG_RPMSG_VIRTIO` missing, or the `vdev0*` carveouts are absent from the device tree. |
| `DRIVER_OK` reached but no `/dev/ttyRPMSG0` | `CONFIG_RPMSG_TTY` missing. Check `dmesg` for the name-service announcement. |
| `/dev/ttyRPMSG0` exists but replies never arrive | TX and RX rings swapped. vring0 is M4 **TX**, vring1 is M4 **RX**. |
| LED does not respond but `ping` works | Wrong pin, LED reversed, or a driver claimed the pad. Apply `dts/stm32mp157c-odyssey-m4-pe9.dtso`. |
| Hard fault in the trace | Read the `pc`, `cfsr` and `bfar` values the fault handler dumps. |
| Everything works, then dies after a `stop`/`start` | Expected if `.data` were loaded only once — it is not; `Reset_Handler` re-copies it from RETRAM on every reset. |

## How it works

### Memory map

All addresses are in the **M4's** view. `stm32_rproc` translates them using the
`dma-ranges` of the `mlahb` node that parents `m4_rproc`.

| Region | M4 address | A7 address | Size | Owner |
|---|---|---|---|---|
| RETRAM | `0x00000000` | `0x38000000` | 64 KiB | firmware: vectors, resource table, code, rodata, `.data` initialisers |
| MCU SRAM1+2 | `0x10000000` | `0x10000000` | 256 KiB | firmware: `.data`, `.bss`, trace buffer, heap, stack |
| `vdev0vring0` | `0x10040000` | — | 4 KiB | **Linux** — M4 TX ring |
| `vdev0vring1` | `0x10041000` | — | 4 KiB | **Linux** — M4 RX ring |
| `vdev0buffer` | `0x10042000` | — | 16 KiB | **Linux** — 32 × 512 B rpmsg buffers |

The linker script describes only the first two. The firmware never hardcodes the
vring addresses; it reads them back from the resource table after Linux
publishes them.

### Two things remoteproc gets pedantic about

1. **`rproc_elf_load_segments()` copies to `p_paddr`, not `p_vaddr`.** Every
   loadable segment's physical address must land inside a device tree carveout,
   or the load fails with no useful message.
2. **`rproc_elf_find_loaded_rsc_table()` matches the `.resource_table` *section
   header's* `sh_addr` against loaded segments.** If that section's VMA differs
   from its LMA, the table is simply not found and the coprocessor starts with
   no virtio device. This is why `.resource_table` sits in RETRAM with no `AT()`
   directive.

`scripts/check-elf.py` asserts both.

### Direction convention

The M4 is the virtio **device**; Linux is the **driver**. This is the detail
most often got backwards:

| Ring | Linux calls it | Contains | From the M4 |
|---|---|---|---|
| vring0 | `rvq`, "input" | buffers Linux posted **empty** | **TX** — fill and return |
| vring1 | `svq`, "output" | buffers Linux posted **filled** | **RX** — read and return |

`stm32_rproc_kick(rproc, vqid)` maps virtqueue *N* to IPCC channel *N*, so
channel 0 is the TX doorbell and channel 1 the RX doorbell.

### IPCC

The mailbox has one register bank per core: CPU1 (A7) at offset `0x00`, CPU2
(M4) at `0x10`. From the M4:

- notify the A7: set `C2SCR` bit `16+n`
- see incoming: read `C1TOC2SR` bit `n`
- release a channel: set `C2SCR` bit `n`
- enable RX interrupts: clear `C2MR` bit `n` (1 masks) and set `C2CR` RXOIE

The M4 vectors IPCC RX on external interrupt **103** (`IPCC_RX1_IRQn`). The ISR
only records which channels fired and releases them; the main loop does the
actual vring work.

The main loop also polls every 50 ms regardless of doorbells, so a notification
lost to a race adds latency instead of wedging the link.

## Owning peripherals

There are three independent gates between Linux and an M4-owned peripheral. On
this board all three are already favourable.

**1. Device tree / pinctrl.** `RSVD` is a *Linux-side reservation only*. In
`pinctrl-stm32.c`:

```c
if (function == STM32_PIN_RSVD) {
        dev_dbg(pctl->dev, "Reserved pins, skipping HW update.\n");
        return 0;
}
```

It claims the pin inside pinctrl/gpiolib so nothing else can take it, and writes
**nothing** to MODER/OTYPER/PUPDR/AFR. The M4 programs the pad itself. Groups
attach to the coprocessor with `&m4_rproc { pinctrl-0 = <&m4_...>; }`.

For PE9 this is optional — nothing in the Odyssey device tree claims it — so
`dts/stm32mp157c-odyssey-m4-pe9.dtso` is purely defensive.

**2. ETZPC, the bus firewall.** No change needed. TF-A's
`set_etzpc_secure_configuration()` programs DECPROT only for STGENC, BKPSRAM,
DDRCTRL, DDRPHYC, CRYP1, HASH1, I2C4, I2C6, IWDG1, RNG1, USART1 and SPI6.
Everything this firmware uses keeps its default non-secure attribute and is
already M4-accessible.

**3. RCC clocks.** The M4 writes `RCC->MC_*ENSETR` while Linux writes
`RCC->MP_*ENSETR`, so **Linux cannot gate off a clock the M4 enabled.** The
kernel-clock *source muxes* are shared single registers set once by TF-A/U-Boot;
read them, never fight over them.

### Phase 2: more peripherals

`include/periph_map.h` holds a verified table — base address, RCC `MC_` register
and bit, exact header pins and AF numbers — so enabling one is a `board.h` edit
plus the noted device tree change.

| Peripheral | Header pins | Device tree change |
|---|---|---|
| **SPI5** | SCK 23, MISO 21, MOSI 19, NSS 24 | none |
| **USART2** | TX 8, RX 10 | none |
| **TIM4 PWM** | CH3 32, CH4 33 | none |
| **SPI2 / I2S2** | SCK 12, MISO 38, MOSI 40, NSS 35 | none |
| **TIM2 PWM** | CH4 29 | none |
| **I2C1** | SCL 28, SDA 27 | `&i2c1 { status = "disabled"; }` |

SPI5 is the recommended next step: all four signals are silkscreened, all four
are free, and it needs no device tree change at all.

## Verification

There is no STM32MP157 attached to the machine this was written on, so
correctness rests on three things: a warning-free cross-compile, a static ELF
check, and a host-side simulation of the Linux side of the link.

### Static ELF check

`scripts/check-elf.py` parses the ELF with no external dependencies and asserts:

- every `PT_LOAD`'s `p_paddr` is inside a device tree carveout, and none overlaps
  the Linux-owned `vdev0*` regions;
- `.resource_table` has VMA == LMA and is covered by a loadable segment;
- the resource table decodes cleanly: version 1, `VIRTIO_ID_RPMSG`, two vrings,
  power-of-two `num` and `align`, `status` starting at 0, `da` left as
  `FW_RSC_ADDR_ANY`, notify ids matching the IPCC channel mapping, and a trace
  buffer inside a carveout;
- `.isr_vector` is at address 0, all 166 entries are present with none null, the
  initial SP is inside MCU SRAM, and the reset vector has the Thumb bit set.

```
paddr=0x00000000 vaddr=0x00000000 filesz=6260    memsz=6260    RETRAM
paddr=0x10000000 vaddr=0x10000000 filesz=0       memsz=17488   MCUSRAM
.resource_table  section addr = 0x00000298, load addr = 0x00000298
OK: ELF layout is consistent with the STM32MP15 remoteproc contract
```

### Host simulation

`tests/run-tests.sh` compiles the **real** `virtqueue.c`, `rpmsg.c` and
`command.c` with a host compiler against mock platform services, maps memory at
the actual carveout addresses (`0x10040000`), and drives them through split
virtqueues laid out with Linux's own `vring_init()` formula. That covers what a
static check cannot:

| Test | What it pins down |
|---|---|
| ring geometry | the used ring starts at base+304 for `num=16, align=16`, and both firmware and driver agree |
| name service | the announcement reaches address 53 with the right name, address and flags |
| command service | every command, including padded and CRLF-terminated input |
| malformed input | unknown commands, missing arguments, non-numeric arguments, bare newlines |
| autonomous blink | toggles at the right period, and `led on` cancels it |
| index wrapping | 64 round trips, taking `avail->idx` and `used->idx` well past the ring size |
| TX exhaustion | exactly 16 sends succeed, the 17th fails cleanly, and it recovers once buffers are recycled |
| oversized payload | truncated to 496 bytes rather than overflowing the buffer |
| bad vring addresses | null, `0xFFFFFFFF` and out-of-range are all rejected |

```
318 checks, 0 failure(s)
```

Structure sizes shared with the kernel (`rpmsg_hdr`, `rpmsg_ns_msg`,
`vring_desc`, `fw_rsc_vdev`, `fw_rsc_trace`) are additionally pinned by
`_Static_assert`, so a padding mistake is a build failure rather than a
misparsed message.

What none of this covers: the actual IPCC register semantics, the RCC clock
bits and the GPIO pad configuration. Those are transcribed from RM0436 and the
kernel/TF-A sources and can only be confirmed on hardware — the staged bring-up
table above is designed to isolate which one is wrong if something fails.

## Layout

```
CMakeLists.txt                    build definition
cmake/arm-none-eabi.cmake         cross toolchain
ld/stm32mp15x_m4.ld               RETRAM + MCU SRAM, resource table placement
include/
  board.h                         the M4-owned pin, endpoint name, alternates
  stm32mp1.h                      RCC / GPIO / IPCC / NVIC / SCB registers
  periph_map.h                    Phase 2 table, compiled out
  resource_table.h                remoteproc structures
  virtio_ring.h  virtqueue.h  rpmsg.h  ipcc.h  gpio.h  system.h  trace.h
src/
  startup.c                       166-entry vector table, reset, fault dump
  system.c                        MC_ clock gating, SysTick time base
  gpio.c                          MODER/OTYPER/OSPEEDR/PUPDR/AFR/BSRR
  ipcc.c                          CPU2 mailbox + IPCC_RX1 ISR
  virtqueue.c                     device-side split ring
  rpmsg.c                         header, name service, endpoints
  rsc_table.c                     RSC_VDEV + RSC_TRACE
  trace.c                         ring buffer + small printf
  command.c                       ASCII command parser, blink timer
  main.c                          bring-up sequence and service loop
dts/stm32mp157c-odyssey-m4-pe9.dtso   optional RSVD reservation for PE9
scripts/deploy.sh  scripts/run.sh  scripts/check-elf.py
tests/
  run-tests.sh                    builds and runs the host simulation
  sim_test.c                      plays the Linux driver against the real code
  sim.h                           ring layout helpers shared with the test
  mock_impl.c                     GPIO / systick / trace / IPCC stand-ins
  mocks/stm32mp1.h                shadows the ARM register header on the host
host/rpmsg_test.sh
docs/header-pinout.md             full 40-pin analysis
```

## References

- `drivers/remoteproc/remoteproc_elf_loader.c`, `remoteproc_core.c`,
  `remoteproc_virtio.c`, `stm32_rproc.c`
- `drivers/rpmsg/virtio_rpmsg_bus.c`, `rpmsg_tty.c`
- `drivers/pinctrl/stm32/pinctrl-stm32.c`
- `drivers/mailbox/stm32-ipcc.c`
- `arch/arm/boot/dts/st/stm32mp151.dtsi`, `stm32mp15-pinctrl.dtsi`,
  `stm32mp157c-odyssey.dts`, `stm32mp157c-odyssey-som.dtsi`
- arm-trusted-firmware: `stm32mp15_rcc.h`, `etzpc.h`,
  `stm32mp1_shared_resources.c`
- ST RM0436 (STM32MP157 reference manual): RCC, GPIO, IPCC chapters
- Virtio 1.0 specification, section 2.4 (split virtqueues)
