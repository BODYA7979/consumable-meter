# consumable-meter

[![CI](https://github.com/BODYA7979/consumable-meter/actions/workflows/ci.yml/badge.svg)](https://github.com/BODYA7979/consumable-meter/actions/workflows/ci.yml)

Firmware for a battery-powered **pulse meter reader** built on a SuperMini
nRF52840 (nice!nano clone). It counts pulses from a utility meter — electricity,
water, or gas — and broadcasts the running total, instantaneous rate, and
battery level to **Home Assistant** over **BTHome v2** BLE advertisements. No
hub, no gateway, no pairing: Home Assistant discovers it automatically.

Runs for well over a year on a single CR2032 thanks to nRF52 System-ON deep
sleep (~2–4 µA idle) with an analog-comparator (LPCOMP) wake on each pulse.

> 🇺🇦 Опис українською: [README_UA.md](README_UA.md).

## Supported meters

Meter type is a **compile-time** choice (one firmware, three builds). Per-type
constants live in [`src/meter_config.h`](src/meter_config.h).

| Type | Example device | Sensor | Per pulse | BLE name |
|------|----------------|--------|-----------|----------|
| Electricity | NiK-2104 | Optical phototransistor (TEPT4400) on A0 / P0.02 | 0.15625 Wh (6400 imp/kWh) | `NiK-2104` |
| Water | Apator PoWoGaz JS90 | Dry-contact reed on A1 / P0.29 | 10 L | `Apator-JS90` |
| Gas | SAMGAS RS/2001-2Р | Dry-contact reed on A1 / P0.29 | 0.01 m³ (100 imp/m³) | `SAMGAS-2001` |

Reported over BTHome v2: quantity (energy / water volume / gas volume),
rate (power / flow rate), and battery %.

## Hardware

- **Board:** SuperMini nRF52840 (nice!nano clone), nRF52840, powered directly
  from a **CR2032** on the 3V3 pin.
- **Electricity sensor:** TEPT4400 phototransistor + ~47 kΩ resistor on
  P0.02 (AIN0 / A0). The meter's optical LED flash pulls the node HIGH; LPCOMP
  detects the crossing at ⅞·VDD.
- **Water / gas sensor:** dry-contact reed switch on P0.29 (AIN5 / A1) with an
  internal pull-up. Idle ≈ VDD, contact closes to 0 V; LPCOMP triggers on the
  DOWN crossing at VDD/2. `EXT_VCC` (P0.13) is driven LOW — no sensor supply
  needed.
- **LED:** P0.15 (active HIGH), a brief flash per pulse.
- **Battery** is read via the internal `analogReadVDDHDIV5()` channel (the
  external analog pin is taken by the sensor).
- **Custom pin map** lives in [`variants/supermini/`](variants/supermini/) — it
  renumbers pins and does **not** match the nice!nano diagram.

## How it works

The design (rationale below) is "Architecture B — System ON deep sleep":

- **SoftDevice / Bluefruit are initialised once** at boot. A BLE send is just
  start/stop advertising.
- The Arduino `loop()` **blocks on a FreeRTOS semaphore**, so the idle task runs
  the core's tickless deep sleep (~2–4 µA). The RTC keeps running, so `millis()`
  stays valid and the inter-pulse interval `dt` can be measured.
- **LPCOMP wakes the CPU as an interrupt (not a reset)** on the pulse edge. The
  ISR just sets a flag; the main loop timestamps the pulse via `millis()`.
- Rate is computed from `dt` (e.g. power = constant / `dt_ms`); a 150 ms
  software debounce rejects phantom pulses.
- The accumulated quantity is **persisted to LittleFS** so the total survives
  reboots, battery changes, and firmware updates.
- A BLE packet is sent every N pulses (**50** for electricity, **1** for
  water/gas) or on an idle-broadcast timer.

### Why System-ON deep sleep (design rationale)

The original spec called for `SYSTEM OFF` between pulses, which turned out to be
unworkable for two linked reasons — both resolved by never calling
`sd_power_system_off()`:

1. **"SoftDevice init once" vs `SYSTEM OFF`.** On the nRF52840, waking from
   `SYSTEM OFF` is *always a full reset* (RAM cleared, SoftDevice off,
   `setup()` re-runs). So the SoftDevice cannot stay initialised across pulses
   in that model.
2. **`dt` can't be measured in `SYSTEM OFF`.** Rate needs the interval between
   pulses, but `SYSTEM OFF` stops all timers (RTC + TIMER) and wake = reset with
   `millis()` back at zero. There is no clock to measure `dt`.

System-ON sleep keeps the SoftDevice and RTC alive at µA-level current, makes
"init once" correct, and makes `dt` measurable — while LPCOMP provides the same
low-power wake an interrupt-on-reset design would have. Because there's no
reset between pulses, RAM retention tricks (`.noinit`, magic numbers,
`RESETREAS`) are unnecessary.

## Downloads (pre-built firmware)

Every push is built by CI, and tagged releases publish ready-to-flash `.uf2`
files on the [Releases](https://github.com/BODYA7979/consumable-meter/releases)
page. Filenames encode the meter type, build profile, and **SoftDevice version**:

```
consumable-meter_<type>_<dev|prod>_s140v<6|7>_<version>.uf2
```

- **Pick `prod`** for a battery (CR2032) deployment; `dev` keeps USB-CDC serial
  for debugging.
- **Pick the right SoftDevice version — this matters.** A `v6` image on a `v7`
  board (or vice versa) flashes but never boots. Most boards are **v6**
  (nice!nano bootloader, app @ `0x26000`); some SuperMini boards are `v7` (S140
  7.3.0, app @ `0x27000`). Check the `SoftDevice:` line in the board's
  `INFO_UF2.TXT` if unsure. Water/gas currently ship only `v6`.

Then double-tap RESET and drop the `.uf2` onto the mounted bootloader drive (see
[flashing](#flashing-uf2-bootloader) below).

## Build & flash

Uses [PlatformIO](https://platformio.org/). Meter type + power profile are
selected by environment:

```bash
# Dev builds keep USB-CDC serial on (debugging):
pio run -e electricity_dev      # also: water_dev, gas_dev

# Prod builds are battery-optimised (NO USB — see note):
pio run -e electricity_prod     # also: water_prod, gas_prod
```

`supermini_nrf52840` / `supermini_prod` remain as aliases of
`electricity_dev` / `electricity_prod`.

**Prod deliberately has no USB.** The `*_prod` envs omit `-DUSBCON
-DUSE_TINYUSB`. If TinyUSB is initialised it pins the 32 MHz HFCLK on (~5 mA)
and prevents deep sleep — draining a CR2032 in about a day. Do not add those
flags to prod.

### Flashing (UF2 bootloader)

The 1200 bps touch-reset does not work on this clone, so upload goes through the
UF2 mass-storage bootloader via a custom [`upload_fix.py`](upload_fix.py) (it
converts the `.hex` to `.uf2` and copies it to the drive):

```bash
pio run -e electricity_prod -t upload
```

**Double-tap the board's RESET button first** to mount the bootloader drive
(`/Volumes/SUPERMINI` or `/Volumes/NICENANO`). The uploader waits up to 60 s for
it. `uf2conv.py` is located automatically inside the installed Adafruit nRF52
BSP — no hardcoded paths.

### Mixed fleet: two SoftDevice versions

These boards ship with **either** a nice!nano bootloader (SoftDevice S140 6.1.1,
app @ `0x26000`) **or** a SuperMini bootloader (S140 7.3.0, app @ `0x27000`).
**The app's link address must match the board's SoftDevice** — a mismatched
image flashes "successfully" but never boots (the board just re-enters the
bootloader).

- Default envs target **v6**.
- For **v7** boards, use `electricity_dev_v7` / `electricity_prod_v7` (they
  select `board = supermini_nrf52840_v7`, which switches to
  [`nrf52840_s140_v7.ld`](nrf52840_s140_v7.ld)).
- Check a board's `INFO_UF2.TXT` (`SoftDevice:` line) to know which to flash.
  `upload_fix.py` reads that line, compares it to the image's link address, and
  **refuses a mismatched flash** instead of silently bricking-to-bootloader.

## Home Assistant

Once flashed, the device advertises as its BLE name (e.g. `NiK-2104`) and Home
Assistant's BTHome integration auto-creates battery / quantity / rate sensors.

The [`ha/`](ha/) folder has ready configs (`nik2104.yaml`, `water.yaml`,
`gas.yaml`) with an adjustable **offset helper** so a corrected sensor can match
the physical meter face while the raw sensor still feeds the Energy Dashboard.
See the comments in each file.

## Repository layout

```
src/main.cpp            Firmware (Architecture B); shared by all meter types
src/meter_config.h      Compile-time per-type constants (BTHome objects, pins, …)
src/pulse_source.cpp    LPCOMP wake source (optical + reed)
src/diag/               Diagnostic-only builds (sensor probe, sleep/BLE floor tests)
boards/                 Custom board JSONs (VID/PID, SoftDevice fwid, ldscript)
variants/supermini/     Custom pin map
nrf52840_s140_v7.ld     Linker script for S140 v7 boards (app @ 0x27000)
platformio.ini          Build environments
upload_fix.py           UF2 upload helper with v6/v7 mismatch guard
ha/                     Home Assistant configs
AGENTS.md               Build notes & non-obvious constraints (for contributors/agents)
```

## Diagnostics

Extra PlatformIO envs flash instrumentation instead of the meter firmware —
`sensor_probe` (live A0 voltage), `sleep_test` (SYSTEM-OFF current floor),
`ble_sleep` / `ble_lpcomp` (BLE + wake-path idle current). See the header
comments in [`platformio.ini`](platformio.ini) and `src/diag/`.

## Contributing

See [AGENTS.md](AGENTS.md) for build details and the critical, non-obvious
hardware/firmware constraints (the no-USB-in-prod rule, the custom board JSON,
the v6/v7 link-address trap, semaphore-based sleep, reed-via-LPCOMP). Please
keep those invariants intact.

## License

[MIT](LICENSE) © 2026 Bohdan Konkevych.
