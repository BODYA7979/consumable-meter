# AGENTS.md

PlatformIO firmware for an nRF52840 optical electricity-meter pulse counter
("NiK-2104") that broadcasts energy/power/battery to Home Assistant over BTHome
v2 BLE. Single C++ firmware (`src/main.cpp`), no test suite.

## Build & upload

- Meter type is a build-time choice: `electricity` / `water` / `gas`, each with a
  `_dev` (USB serial) and `_prod` (battery, no USB) env.
- Build dev: `pio run -e electricity_dev` (also `water_dev`, `gas_dev`).
- Build prod (battery): `pio run -e electricity_prod` (also `water_prod`, `gas_prod`).
- `supermini_nrf52840` / `supermini_prod` remain as aliases of
  `electricity_dev` / `electricity_prod`.
- **Mixed fleet: two SoftDevice versions.** Boards ship EITHER a nice!nano
  bootloader (S140 6.1.1, app @ `0x26000`) OR a SuperMini bootloader (S140
  7.3.0, app @ `0x27000`). The default envs target v6
  (`boards/supermini_nrf52840.json`); `electricity_dev_v7` / `electricity_prod_v7`
  target v7 via `board = supermini_nrf52840_v7` + the repo-root
  `nrf52840_s140_v7.ld`. Read a board's `INFO_UF2.TXT` (`SoftDevice:` line) to
  know which env to flash. Only electricity has `_v7` envs so far; add
  `water_*_v7` / `gas_*_v7` the same way (one `extends` + `board =` override) if a
  v7 board of that type appears.
- Upload: `pio run -e <env> -t upload` — **you must double-tap the board's RESET
  button first** to mount the UF2 bootloader drive (`/Volumes/SUPERMINI` or
  `/Volumes/NICENANO`). Upload waits up to 60 s for it.
- Upload uses a custom `upload_fix.py` (`extra_scripts`), NOT serial DFU: the
  1200 bps touch-reset does not work on this clone, so PlatformIO's serial-DFU
  autodetect would hang forever. The script converts `.hex` -> `.uf2` and `cp`s
  it to the drive. A non-zero `cp` rc / I/O error on the last flush is the
  normal success signal (bootloader ejects the drive mid-write); success is
  confirmed by the drive disappearing. Before copying, the script reads the
  board's `INFO_UF2.TXT` SoftDevice version and the UF2's link address and
  ABORTS on a v6/v7 mismatch (which would otherwise silently loop the board in
  the bootloader). An unreadable `INFO_UF2.TXT` only warns, never blocks.
- `upload_fix.py` locates `uf2conv.py` automatically inside the installed
  Adafruit nRF52 BSP (`resolve_uf2conv()` uses the PlatformIO package dir, so it
  is version-agnostic), with a `~/.platformio/...` fallback. No hardcoded path to
  update on a BSP bump.

## Environments (platformio.ini)

All working envs extend a shared `[base]` section and add `-DMETER_ELECTRICITY |
-DMETER_WATER | -DMETER_GAS` plus power knobs. `*_dev` keep USB-CDC serial on;
`*_prod` drop USB and lower power (see the prod constraint below). `meter_config.h`
turns the meter-type macro into per-type constants (BTHome object, per-pulse
increment, rate constant, sensor wake config, BLE name). All meter envs share
`build_src_filter = +<*> -<diag/>` (one configurable `pulse_source.cpp`, no file
swap). Diag envs (`sensor_probe` / `sleep_test` / `ble_*`) still extend the
electricity alias and swap `build_src_filter` to a single file under `src/diag/`.

## Critical, non-obvious constraints

- **Prod has no USB on purpose.** `supermini_prod` intentionally omits
  `-DUSBCON -DUSE_TINYUSB`. The Adafruit core inits TinyUSB whenever
  `USE_TINYUSB` is defined, which pins the 32 MHz HFCLK on (~5 mA) and prevents
  deep sleep, killing a CR2032 in ~a day. Do NOT add those flags back to prod.
- **Custom board JSON is required.** VID/PID `0x1209:0x5285`, SoftDevice fwid,
  and linker script live in `boards/supermini_nrf52840.json`, not in
  `platformio.ini`. Putting `hwids` (an array) directly in `platformio.ini`
  makes the Adafruit builder crash with `IndexError`. Don't move VID/PID to
  `-D` flags either (redefinition warnings).
- **App link address MUST match the board's SoftDevice.** S140 v6 -> app @
  `0x26000`, S140 v7 -> app @ `0x27000`. A v7-linked image on a v6 board (or vice
  versa) flashes "successfully" but never boots — the board just re-enters the
  bootloader with the UF2 drive re-appearing. This is the whole reason for the
  `_v7` envs (`board = supermini_nrf52840_v7`, which only changes the ldscript +
  `sd_version`) and the `upload_fix.py` guard. The BSP ships only
  `nrf52840_s140_v6.ld`; the v7 script lives in the repo root and the linker
  finds it via the cwd. Determine a board's version from `INFO_UF2.TXT`, never
  assume.
- **App link address MUST match the board's SoftDevice.** S140 v6 -> app @
  `0x26000`, S140 v7 -> app @ `0x27000` (the only nrf52840 ldscript in the BSP is
  v6; the v7 one, `nrf52840_s140_v7.ld`, lives in the repo root and the linker
  finds it via the cwd). A v7-linked image on a v6 board (or vice versa) flashes
  "successfully" but never boots — the board just re-enters the bootloader with
  the UF2 drive re-appearing. This is the whole reason for the `_v7` envs / second
  board JSON and the `upload_fix.py` guard. Determine a board's version from
  `INFO_UF2.TXT`, never assume.
- **Custom pin map** in `variants/supermini/` (wired via `board_build.variant` +
  `board_build.variants_dir`). It renumbers pins and does NOT match the
  nice!nano diagram. Key pins: sensor A0 = P0.02/AIN0 (D15), LED = P0.15
  (active HIGH, D22), `EXT_VCC` = P0.13. Battery is read via `analogReadVDDHDIV5()`.
- **Sleep needs a FreeRTOS semaphore, not `waitForEvent()`.** A plain
  `waitForEvent()` in `loop()` does not sleep (the loop task never blocks, idle
  task never runs, CPU spins ~5 mA). `loop()` blocks on a semaphore so the idle
  task runs tickless deep-sleep. Preserve this if you touch the loop.
- **Reed switch wakes via LPCOMP, NOT GPIO/attachInterrupt.** Water/gas meters
  use a dry-contact reed on **A1 / P0.29 (= AIN5, despite the variant comment
  saying "AIN6")** with an internal pull-up; idle ~VDD, close = 0 V, so LPCOMP
  triggers on the DOWN crossing at VDD/2 — the same proven ~µA wake path as the
  optical sensor. A naive `attachInterrupt`/GPIO-edge keeps HFCLK on (hundreds of
  µA / mA) and kills a CR2032. `EXT_VCC` is driven LOW for reed builds (no sensor
  supply needed). All this is config in `meter_config.h` (`PULSE_*`).

## Source of truth

Trust `src/main.cpp` + `src/meter_config.h` over prose. `README.md` /
`README_UA.md` carry the user-facing overview and the architecture rationale
(System ON deep sleep, LPCOMP wake, the two original-spec contradictions).
Design facts to keep straight: N pulses per BLE send is **50** for electricity
and **1** for water/gas; the accumulated quantity is persisted to **LittleFS**;
sleep blocks on a **FreeRTOS semaphore** (a plain `waitForEvent()` does not
sleep here).

`ha/nik2104.yaml` is the matching Home Assistant config (offset helper for
aligning device reading to the physical meter face).
