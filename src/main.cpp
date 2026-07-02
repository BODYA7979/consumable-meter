/*
 * Pulse consumable meter -> Home Assistant (BTHome v2 BLE)
 * Target: SuperMini nRF52840 (nice!nano clone), SoftDevice S140 v6 (6.1.1), CR2032.
 *
 * Meter TYPE is chosen at build time: -DMETER_ELECTRICITY | -DMETER_WATER |
 * -DMETER_GAS (see src/meter_config.h). All types share this file; only per-type
 * constants (BTHome object, per-pulse increment, rate constant, sensor wake
 * config, name) differ.
 *
 * ARCHITECTURE B (System ON deep sleep):
 *   - SoftDevice/Bluefruit initialised ONCE at boot.
 *   - The loop task BLOCKS on a FreeRTOS semaphore, so the idle task runs the
 *     core's tickless deep-sleep (~uA). RTC keeps running so millis() stays
 *     valid and inter-pulse dt can be measured.
 *   - LPCOMP wakes the CPU as an INTERRUPT (not a reset) on the pulse edge. The
 *     wake source lives in pulse_source.cpp (same LPCOMP block for both the
 *     optical phototransistor and the reed switch; see meter_config.h).
 *
 * Generalised quantity/rate:
 *   quantity = energy / water volume / gas volume. Accumulated in a uint64
 *              sub-unit; reported BTHome raw = accum / QTY_ACCUM_PER_RAW.
 *   rate     = power / volume flow rate.  rate_raw = RATE_CONST / dt_ms.
 */

#include <Arduino.h>
#include <bluefruit.h>
#include <Adafruit_LittleFS.h>
#include <InternalFileSystem.h>
using namespace Adafruit_LittleFS_Namespace;
#include <FreeRTOS.h>
#include <semphr.h>

#include "meter_config.h"
#include "pulse_source.h"

// ----------------------------- Configuration -------------------------------
#define DEBOUNCE_MS             150UL          // phantom-pulse guard

#ifndef ADV_PERIOD_MS
#define ADV_PERIOD_MS           5000UL         // idle broadcast period (dev = 5 s)
#endif
#ifndef ADV_BURST_INTERVAL_MS
#define ADV_BURST_INTERVAL_MS   100UL
#endif
#ifndef ADV_BURST_SEC
#define ADV_BURST_SEC           1
#endif

#ifndef DEBUG_SERIAL
#define DEBUG_SERIAL            1
#endif
#ifndef TX_POWER_DBM
#define TX_POWER_DBM            4
#endif
#ifndef ENABLE_LED_PULSE
#define ENABLE_LED_PULSE        1
#endif

// ------------------------------ Debug logging ------------------------------
#if DEBUG_SERIAL
  #define DBG_BEGIN()                                              \
      do {                                                         \
        Serial.begin(115200);                                      \
        uint32_t _t0 = millis();                                   \
        while (!Serial && (millis() - _t0 < 2000)) { delay(10); }  \
      } while (0)
  #define DBG(...)         Serial.println(__VA_ARGS__)
  #define DBG_PRINTF(...)  Serial.printf(__VA_ARGS__)
#else
  #define DBG_BEGIN()      do {} while (0)
  #define DBG(...)         do {} while (0)
  #define DBG_PRINTF(...)  do {} while (0)
#endif

// --------------------------------- State -----------------------------------
static SemaphoreHandle_t g_pulseSem = NULL;   // given by pulse-source ISR

uint32_t g_pulseCount      = 0;
uint32_t g_pulsesSinceSend = 0;
uint32_t g_lastPulseMs     = 0;
uint32_t g_lastSendMs      = 0;
uint64_t g_qty_accum       = 0;   // accumulated quantity (sub-units, see meter_config.h)
uint64_t g_lastSavedAccum  = 0;   // accumulator value at last flash save
uint32_t g_rate_raw        = 0;   // last computed rate in BTHome object raw units
bool     g_haveLastPulse   = false;

// --------------------- Quantity persistence (internal flash) ----------------
// Persist the running accumulator to LittleFS so it survives reboots / battery
// changes. To limit flash wear vs energy lost on an abrupt power cut, persist
// only after each +QTY_SAVE_ACCUM. A rare reboot can lose < that; correct via
// the HA offset helper.
#define METER_FILE              "/meter.bin"

static void loadQuantity(void)
{
  InternalFS.begin();
  File f(InternalFS);
  if (f.open(METER_FILE, FILE_O_READ))
  {
    uint64_t v = 0;
    if (f.read((void *)&v, sizeof(v)) == (int)sizeof(v))
      g_qty_accum = v;
    f.close();
  }
  g_lastSavedAccum = g_qty_accum;
}

static void saveQuantity(void)
{
  InternalFS.remove(METER_FILE);
  File f(InternalFS);
  if (f.open(METER_FILE, FILE_O_WRITE))
  {
    uint64_t v = g_qty_accum;
    f.write((const uint8_t *)&v, sizeof(v));
    f.close();
  }
  g_lastSavedAccum = g_qty_accum;
}

// ----------------------------- Battery reading ------------------------------
// analogReadVDDHDIV5() returns the raw SAADC code of VDDH/5 (internal 0.6V ref,
// 1/6 gain, full-scale 3.6V). VDDH_mV = raw * 18000 / 4096.
static uint8_t readBatteryPercent(void)
{
  analogReadResolution(12);
  uint32_t raw = analogReadVDDHDIV5();
  uint32_t mv  = (raw * 18000UL) / 4096UL;

  if (mv <= BATT_MV_EMPTY) return 0;
  if (mv >= BATT_MV_FULL)  return 100;
  return (uint8_t)(((mv - BATT_MV_EMPTY) * 100UL) / (BATT_MV_FULL - BATT_MV_EMPTY));
}

// --------------------------- BTHome advertisement ---------------------------
static void sendBTHome(void)
{
  const uint8_t  battery  = readBatteryPercent();
  const uint32_t qty_raw  = (uint32_t)(g_qty_accum / QTY_ACCUM_PER_RAW);
  const uint32_t rate_raw = g_rate_raw;

  // BTHome requires object ids in ascending order. For every meter type:
  //   BATTERY(0x01) < RATE < QTY   (0x0B<0x4D ; 0x49<0x4F ; 0x49<0x4C).
  uint8_t svc[16];
  uint8_t n = 0;
  svc[n++] = BTHOME_UUID_LSB;          // 0xD2 (UUID 0xFCD2, little-endian)
  svc[n++] = BTHOME_UUID_MSB;          // 0xFC
  svc[n++] = BTHOME_DEVINFO;           // 0x40

  svc[n++] = BTHOME_ID_BATTERY;        // 0x01
  svc[n++] = battery;

  svc[n++] = RATE_OBJ_ID;
  for (uint8_t i = 0; i < RATE_OBJ_BYTES; i++)
    svc[n++] = (uint8_t)((rate_raw >> (8 * i)) & 0xFF);

  svc[n++] = QTY_OBJ_ID;
  for (uint8_t i = 0; i < QTY_OBJ_BYTES; i++)
    svc[n++] = (uint8_t)((qty_raw >> (8 * i)) & 0xFF);

  // BURST advertising: advertise for ADV_BURST_SEC (SoftDevice auto-stops), radio
  // off the rest of the time. start() is non-blocking so pulse counting stays
  // responsive.
  Bluefruit.Advertising.stop();
  Bluefruit.Advertising.clearData();
  Bluefruit.Advertising.setType(BLE_GAP_ADV_TYPE_NONCONNECTABLE_NONSCANNABLE_UNDIRECTED);
  Bluefruit.Advertising.addFlags(BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE);
  Bluefruit.Advertising.addData(BLE_GAP_AD_TYPE_SERVICE_DATA, svc, n);
  Bluefruit.Advertising.addName();

  Bluefruit.Advertising.setIntervalMS(ADV_BURST_INTERVAL_MS, ADV_BURST_INTERVAL_MS);
  Bluefruit.Advertising.start(ADV_BURST_SEC);

  DBG_PRINTF("BLE: batt=%u%% qty_raw=%lu rate_raw=%lu\n",
             battery, (unsigned long)qty_raw, (unsigned long)rate_raw);
}

// ----------------------------- Pulse processing -----------------------------
static void processPulse(uint32_t now)
{
  // Debounce: reject pulses sooner than DEBOUNCE_MS after the last accepted one
  // (does not update the reference timestamp).
  if (g_haveLastPulse && (uint32_t)(now - g_lastPulseMs) < DEBOUNCE_MS)
    return;

  if (g_haveLastPulse)
  {
    uint32_t dt = (uint32_t)(now - g_lastPulseMs);
    if (dt > 0)
    {
      uint32_t r = (uint32_t)(RATE_CONST / dt);
      if (r > RATE_MAX) r = RATE_MAX;
      g_rate_raw = r;
    }
  }

  g_lastPulseMs   = now;
  g_haveLastPulse = true;
  g_pulseCount++;
  g_pulsesSinceSend++;
  g_qty_accum += QTY_ACCUM_PER_PULSE;

  // Persist only after enough new quantity accumulated (limits flash wear).
  if (g_qty_accum - g_lastSavedAccum >= QTY_SAVE_ACCUM)
    saveQuantity();

#if ENABLE_LED_PULSE
  digitalWrite(PIN_LED, HIGH);     // active HIGH (variant LED_STATE_ON = 1)
  delay(2);
  digitalWrite(PIN_LED, LOW);
#endif

  DBG_PRINTF("Pulse #%lu rate_raw=%lu pending=%lu/%u\n",
             (unsigned long)g_pulseCount, (unsigned long)g_rate_raw,
             (unsigned long)g_pulsesSinceSend, PULSES_PER_BLE_SEND);

  if (g_pulsesSinceSend >= PULSES_PER_BLE_SEND)
  {
    sendBTHome();
    g_pulsesSinceSend = 0;
    g_lastSendMs = now;
  }
}

// ---------------------------------- Setup -----------------------------------
void setup(void)
{
  // The variant turns the LED on at boot; turn it off immediately to save power.
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, LOW);

  DBG_BEGIN();
  DBG("");
  DBG("=== " DEVICE_NAME " BTHome v2 meter (Architecture B) ===");

  Bluefruit.begin();                 // SoftDevice init ONCE
  Bluefruit.setName(DEVICE_NAME);
  Bluefruit.setTxPower(TX_POWER_DBM);
  Bluefruit.autoConnLed(false);

#if !defined(ENABLE_DCDC) || (ENABLE_DCDC)
  sd_power_dcdc_mode_set(NRF_POWER_DCDC_ENABLE);
#endif
  sd_power_mode_set(NRF_POWER_MODE_LOWPWR);

  g_pulseSem = xSemaphoreCreateBinary();
  pulseSourceBegin(g_pulseSem);

  loadQuantity();
  g_lastSendMs = millis();
  sendBTHome();

  DBG("[init] Done. Entering low-power loop (waiting for pulses).");
}

// ---------------------------------- Loop ------------------------------------
void loop(void)
{
  // Block (-> idle task -> tickless deep-sleep) until a pulse ISR signals, or
  // ADV_PERIOD_MS elapses (idle heartbeat).
  if (xSemaphoreTake(g_pulseSem, pdMS_TO_TICKS(ADV_PERIOD_MS)) == pdTRUE)
    processPulse(millis());

  if ((uint32_t)(millis() - g_lastSendMs) >= ADV_PERIOD_MS)
  {
    sendBTHome();
    g_pulsesSinceSend = 0;
    g_lastSendMs = millis();
  }
}
