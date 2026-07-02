// ---------------------------------------------------------------------------
// BLE + LPCOMP sleep test.
//
// Exactly the ble_sleep test PLUS the production LPCOMP wake source (same
// REFSEL / ANADETECT Up / HYST / INTENSET / priority), the ISR that gives the
// semaphore, and a loop that blocks on that semaphore. NO SAADC, NO LittleFS.
// EXT_VCC is driven HIGH (sensor powered) to match production exactly.
//
// Measure board current from the battery (USB unplugged):
//   * ~0.9 mA   -> LPCOMP is the culprit (static draw, or the input is floating/
//                  noisy and the comparator chatters, waking the CPU nonstop).
//                  Try shorting A0/P0.02 to GND: if it collapses -> input chatter.
//   * ~13 uA    -> LPCOMP is fine -> the 0.9 mA comes from LittleFS/InternalFS.
//
// Build & flash:  pio run -e ble_lpcomp -t upload   (double-tap RESET)
// Advertises as "NiK-LPCOMP".
// ---------------------------------------------------------------------------
#include <Arduino.h>
#include <bluefruit.h>
#include <FreeRTOS.h>
#include <semphr.h>

static SemaphoreHandle_t sem;

#ifndef LPCOMP_REF_DIV
#define LPCOMP_REF_DIV LPCOMP_REFSEL_REFSEL_Ref7_8Vdd
#endif

extern "C" void COMP_LPCOMP_IRQHandler(void)
{
  if (NRF_LPCOMP->EVENTS_UP)
  {
    NRF_LPCOMP->EVENTS_UP = 0;
    (void)NRF_LPCOMP->EVENTS_UP;
    if (sem)
    {
      BaseType_t hpw = pdFALSE;
      xSemaphoreGiveFromISR(sem, &hpw);
      portYIELD_FROM_ISR(hpw);
    }
  }
}

static void configureLPCOMP(void)
{
  NRF_LPCOMP->ENABLE    = LPCOMP_ENABLE_ENABLE_Disabled;
  NRF_LPCOMP->PSEL      = (LPCOMP_PSEL_PSEL_AnalogInput0 << LPCOMP_PSEL_PSEL_Pos);
  NRF_LPCOMP->REFSEL    = (LPCOMP_REF_DIV << LPCOMP_REFSEL_REFSEL_Pos);
  NRF_LPCOMP->ANADETECT = (LPCOMP_ANADETECT_ANADETECT_Up << LPCOMP_ANADETECT_ANADETECT_Pos);
#if !defined(LPCOMP_HYST) || (LPCOMP_HYST)
  NRF_LPCOMP->HYST      = (LPCOMP_HYST_HYST_Enabled << LPCOMP_HYST_HYST_Pos);
#endif
  NRF_LPCOMP->EVENTS_READY = 0;
  NRF_LPCOMP->EVENTS_DOWN  = 0;
  NRF_LPCOMP->EVENTS_UP    = 0;
  NRF_LPCOMP->EVENTS_CROSS = 0;
  NRF_LPCOMP->INTENSET     = (LPCOMP_INTENSET_UP_Set << LPCOMP_INTENSET_UP_Pos);
  NVIC_SetPriority(LPCOMP_IRQn, 6);
  NVIC_ClearPendingIRQ(LPCOMP_IRQn);
  NVIC_EnableIRQ(LPCOMP_IRQn);
  NRF_LPCOMP->ENABLE      = LPCOMP_ENABLE_ENABLE_Enabled;
  NRF_LPCOMP->TASKS_START = 1;
  while (NRF_LPCOMP->EVENTS_READY == 0) { }
}

void setup()
{
  pinMode(PIN_LED, OUTPUT);  digitalWrite(PIN_LED, LOW);
  pinMode(EXT_VCC, OUTPUT);
#ifdef LP_NO_EXTVCC
  digitalWrite(EXT_VCC, LOW);   // sensor UNPOWERED: isolate LPCOMP from sensor current
#else
  digitalWrite(EXT_VCC, HIGH);  // sensor powered (matches prod)
#endif

  Bluefruit.begin();
  Bluefruit.setName("NiK-LPCOMP");
  Bluefruit.setTxPower(4);
  Bluefruit.autoConnLed(false);
  sd_power_dcdc_mode_set(NRF_POWER_DCDC_ENABLE);

  Bluefruit.Advertising.clearData();
  Bluefruit.Advertising.setType(BLE_GAP_ADV_TYPE_NONCONNECTABLE_NONSCANNABLE_UNDIRECTED);
  Bluefruit.Advertising.addFlags(BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE);
  Bluefruit.Advertising.addName();
  Bluefruit.Advertising.setIntervalMS(3000, 3000);
  Bluefruit.Advertising.start(0);

  sem = xSemaphoreCreateBinary();
  configureLPCOMP();
}

void loop()
{
  xSemaphoreTake(sem, pdMS_TO_TICKS(300000));
}
