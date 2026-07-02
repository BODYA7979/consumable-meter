// ---------------------------------------------------------------------------
// BLE-only sleep floor test.
//
// Brings up exactly what the production firmware does for radio + sleep, but
// NOTHING else: SoftDevice + continuous advertising + DC/DC, then the loop task
// blocks forever so the idle task runs tickless deep-sleep. No LPCOMP, no SAADC
// battery read, no LittleFS, sensor supply (EXT_VCC) OFF.
//
// Measure the board current from the battery (USB unplugged):
//   * ~tens of uA  -> the SoftDevice + advertising + sleep path is fine, so the
//                     ~0.9 mA seen in the real firmware comes from our extra
//                     peripherals (LPCOMP / LittleFS) -> hunt those next.
//   * ~0.9 mA      -> the floor is the SoftDevice/advertising/sleep itself
//                     -> investigate DC/DC, advertising interval, clock.
//
// Build & flash:  pio run -e ble_sleep -t upload   (double-tap RESET)
// Advertises as "NiK-SLEEP" (no payload) so you can also confirm it is alive.
// ---------------------------------------------------------------------------
#include <Arduino.h>
#include <bluefruit.h>
#include <FreeRTOS.h>
#include <semphr.h>

static SemaphoreHandle_t sem;

void setup()
{
  // Match prod: LED off, EXT_VCC HIGH (driving it LOW back-powers the board to
  // ~13 mA on this clone). HIGH is the operational low-current state.
  pinMode(PIN_LED, OUTPUT);  digitalWrite(PIN_LED, LOW);
  pinMode(EXT_VCC, OUTPUT);  digitalWrite(EXT_VCC, HIGH);

  Bluefruit.begin();
  Bluefruit.setName("NiK-SLEEP");
  Bluefruit.setTxPower(4);
  Bluefruit.autoConnLed(false);
  sd_power_dcdc_mode_set(NRF_POWER_DCDC_ENABLE);

  Bluefruit.Advertising.clearData();
  Bluefruit.Advertising.setType(BLE_GAP_ADV_TYPE_NONCONNECTABLE_NONSCANNABLE_UNDIRECTED);
  Bluefruit.Advertising.addFlags(BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE);
  Bluefruit.Advertising.addName();
  Bluefruit.Advertising.setIntervalMS(3000, 3000);  // same as prod
  Bluefruit.Advertising.start(0);                   // advertise forever

  sem = xSemaphoreCreateBinary();
}

void loop()
{
  // Block forever -> idle task -> tickless deep-sleep, SoftDevice keeps adv.
  xSemaphoreTake(sem, portMAX_DELAY);
}
