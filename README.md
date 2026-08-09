# HT-100 — simulated UCO tank sensor firmware

Firmware for a battery-powered, LTE-M connected tank-level sensor for used
cooking oil collection, plus the simulated world it runs in.

There is no hardware. The same application code compiles two ways: a host
binary with a virtual clock, so a five-year battery scenario runs in
milliseconds, and a bare-metal ARM binary for STM32L432KC. The firmware asks
its HAL for an echo distance and gets a number back; it cannot tell whether a
ToF module or a Python script produced it. That is the point — the logic
under test is the logic that would ship.

## Why build it this way

Devices in this class live somewhere you cannot reach. Debugging means a log
file and a guess. So rather than write firmware and hope, this project builds
the firmware *and* an adversarial simulator of its environment: a tank that
fills and gets collected, a modem that loses coverage, a battery that drains,
Calgary in January.

Three processes, matching the real topology. The firmware pushes 16-byte
binary packets through a virtual modem. A bridge decodes them. A browser
renders. The firmware has no web server on it, because a real device would
not have one either.

## Device spec

| Subsystem    | Part class                               | Interface       |
|--------------|------------------------------------------|-----------------|
| MCU          | STM32L432KC (Cortex-M4, ultra-low-power) | —               |
| Level sensor | Time-of-flight ranging module            | UART, raw echo  |
| Motion       | LIS2DH12-class accelerometer             | I2C + INT1      |
| Modem        | LTE-M, BG95 / SARA-R4 class              | UART, AT set    |
| Power        | 2x D-cell LiSOCl2, 19 Ah @ 3.6 V         | coulomb-counted |
| Storage      | SPI NOR 4 MB                             | log + OTA slot  |

## Requirements under test

- **R1** 5-year battery life at nominal duty cycle
- **R2** ±2 cm accuracy over a 120 cm tank
- **R3** 4 measurements/day, 1 batched uplink/day
- **R4** Theft detected and uplinked within 15 min
- **R5** 72 h without coverage, zero data loss
- **R6** −35 °C to +60 °C
- **R7** Never bricks, always OTA-recoverable

## Running it

```sh
cmake --preset sim && cmake --build build/sim
python tools/bridge.py          # http://localhost:8420
```

Cross-compile check for the embedded target:

```sh
cmake --preset stm32 && cmake --build build/stm32
arm-none-eabi-size build/stm32/ht100.elf
```

The dashboard injects faults into the running device — a 3am drain, a 72-hour
coverage outage, a drop to −31 °C. Each one opens an assertion panel stating
what should happen, what was observed, and a live pass/fail verdict read back
from the device's own telemetry.

## Findings

**F1 — theft detection cannot meet R4 at the current cadence.** Measuring
every 6 h means a 15-minute drain is only ever seen as a slow average: 340 mm
over 6 h reads as 57 mm/h, well under the 400 mm/h alarm threshold. The tank
empties and the device reports business as usual. The naive fix — lowering the
threshold — makes it worse, because ordinary consumption starts tripping it
and every false alarm costs battery and customer trust. The real fix is
architectural: an interrupt-driven wake off the accelerometer, so motion
starts a fast sampling burst independent of the 6 h timer.

**F2 — the backend cannot see what the device has not sent.** Uplinks are
batched 4:1, so the dashboard's level can lag reality by up to 24 h. Not a
bug; a genuine property of a duty-cycled device. Surfaced in the test harness
rather than hidden, because it changes what "real-time visibility" can mean.

**F3 — integer truncation in the world model silently froze the tank.**
`(60 * seconds) / 86400` evaluates to 0 for any step under a day. No warning,
no crash, just a tank that never filled. Fixed with an accumulator that
carries the remainder. The same class of bug had zeroed the self-discharge
model.

**F4 — the temperature formula was wrong in both the firmware and the sim,
identically.** Both fed tenths-of-a-degree into a formula expecting degrees.
Because the errors matched, they nearly cancelled, and the residual showed as
a plausible-looking 58 mm offset rather than an obvious failure. Two wrongs
almost making a right is the hardest kind to spot.

**F5 — busy-wait in `hal_stm32.c:hal_time_sleep_ms`.** Spins on `wfi` instead
of entering STOP2: ~5 mA where it should be ~2 µA. Left visible and commented
rather than silently wrong.

## Layout

app/ portable C99, zero vendor headers, the firmware logic
hal/ the hardware boundary: narrow headers, no vendor types
port/sim/ host implementation, virtual clock, the simulated world
port/stm32/ bare-metal registers, startup, linker script
tools/ backend bridge (Python stdlib only)
web/ instrument dashboard and assertion harness

## Not done yet

Real AT command layer (parser, registration state machine, PSM negotiation),
the accelerometer wake path from F1, power budget documentation, unit test
suite, bootloader and OTA.