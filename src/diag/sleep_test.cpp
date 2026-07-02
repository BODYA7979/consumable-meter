// ---------------------------------------------------------------------------
// Deep-sleep isolation test.
//
// Puts the nRF52840 into SYSTEM OFF -- the deepest sleep the chip has
// (~0.5-1.5 uA). Everything the firmware can control is driven to its lowest
// state first. Measure the BOARD current (from the coin cell, USB unplugged)
// while it sits here:
//
//   * still ~milliamps -> the draw is the BOARD HARDWARE (LDO / charger
//                         parasitic back-feed), NOT the MCU. No firmware change
//                         can lower it; it needs a hardware fix.
//   * drops to ~microamps -> the MCU CAN sleep on this board, so the normal
//                            meter firmware simply is not sleeping, and that is
//                            a software bug we can fix.
//
// Build & flash:  pio run -e sleep_test -t upload   (double-tap RESET to flash)
// NOTE: after this runs the device is in System OFF (looks "dead"); only a
// RESET / re-flash brings it back. That is expected.
// ---------------------------------------------------------------------------
#include <Arduino.h>

void setup()
{
  // Turn off the two pins the variant drives HIGH at boot.
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, LOW);     // LED off
  pinMode(EXT_VCC, OUTPUT);
  // P0.13 HIGH is the low-power state on THIS board (LOW turns the onboard
  // regulator ON and draws ~13 mA - inverted vs the vendor docs, confirmed by
  // measurement). Keep HIGH to read the real ~0.2 mA hardware floor.
  digitalWrite(EXT_VCC, HIGH);

  // Give the rails a moment to settle so a slow meter reads the final value.
  delay(50);

  // Enter SYSTEM OFF: lowest-power state of the nRF52840. No SoftDevice is
  // enabled in this sketch, so POWER is directly accessible.
  NRF_POWER->SYSTEMOFF = 1;

  // Should never get here.
  while (1) { __WFE(); __WFI(); }
}

void loop() {}
