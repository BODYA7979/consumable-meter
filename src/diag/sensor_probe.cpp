// Live voltage probe on the sensor pin (P0.02 / AIN0) for the NiK-2104 meter.
// Build & flash:  pio run -e sensor_probe -t upload   then open serial @115200.
//
// Aim the phototransistor at the meter's pulse LED and read the numbers:
//   - DARK voltage  (meter LED off)
//   - FLASH voltage (meter LED on)
//   - direction: does the flash pull the voltage DOWN or push it UP?
// Then set LPCOMP_REF_DIV / LPCOMP_DETECT_DIR in the meter firmware accordingly.

#include <Arduino.h>
#include <Adafruit_TinyUSB.h>   // provides the USB-CDC `Serial` object

#ifndef PIN_SENSOR
#define PIN_SENSOR  A0          // = P0.02 / AIN0 in the supermini variant
#endif

static uint32_t readMv(void)
{
  uint32_t raw = analogRead(PIN_SENSOR);
  return (raw * 3600UL) / 4096UL;   // default ref 0.6 V, gain 1/6 -> full scale 3.6 V
}

void setup(void)
{
  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && (millis() - t0 < 3000)) { delay(10); }
  analogReadResolution(12);

  Serial.println();
  Serial.println("=== NiK-2104 SENSOR PROBE (P0.02 / AIN0) ===");
  Serial.println("Aim sensor at the meter pulse LED; shield from ambient light.");
  Serial.println("Watch dark mV vs flash mV, and which way it moves.");
  Serial.println("'DIP'/'RISE' = crossings of the running midpoint (= a pulse edge).");
}

void loop(void)
{
  static uint32_t mn = 99999, mx = 0;
  static uint32_t dips = 0, rises = 0, lastPrint = 0;
  static int      state = 0;               // -1 below mid, +1 above mid

  uint32_t mv = readMv();
  if (mv < mn) mn = mv;
  if (mv > mx) mx = mv;

  uint32_t mid  = (mn + mx) / 2;
  uint32_t hyst = ((mx - mn) / 8) + 20;    // adaptive noise guard

  if (state >= 0 && mv + hyst < mid) { state = -1; dips++;
      Serial.printf("  >> DIP  to %4lu mV  (dips=%lu)\n",  (unsigned long)mv, (unsigned long)dips); }
  else if (state <= 0 && mv > mid + hyst) { state = 1; rises++;
      Serial.printf("  << RISE to %4lu mV  (rises=%lu)\n", (unsigned long)mv, (unsigned long)rises); }

  if (millis() - lastPrint >= 500)
  {
    lastPrint = millis();
    Serial.printf("mv=%4lu  min=%4lu  max=%4lu  mid=%4lu  dips=%lu rises=%lu\n",
        (unsigned long)mv, (unsigned long)mn, (unsigned long)mx, (unsigned long)mid,
        (unsigned long)dips, (unsigned long)rises);
  }
  delay(5);
}
