#include <Arduino.h>
#include <nrf.h>
#include <nrf_gpio.h>
#include "pulse_source.h"
#include "meter_config.h"

static SemaphoreHandle_t s_pulseSem = NULL;

// Shared COMP/LPCOMP vector. We clear only the event our config detects (UP for
// optical, DOWN for reed), then give the semaphore. The millis() timestamp is
// taken in the loop, not here (no RTOS tick APIs in ISR beyond the FromISR give).
extern "C" void COMP_LPCOMP_IRQHandler(void)
{
#if (PULSE_ANADETECT == LPCOMP_ANADETECT_ANADETECT_Up)
  if (NRF_LPCOMP->EVENTS_UP)
  {
    NRF_LPCOMP->EVENTS_UP = 0;
    (void)NRF_LPCOMP->EVENTS_UP;   // read-back: flush write, avoid re-entry
#else
  if (NRF_LPCOMP->EVENTS_DOWN)
  {
    NRF_LPCOMP->EVENTS_DOWN = 0;
    (void)NRF_LPCOMP->EVENTS_DOWN;
#endif
    if (s_pulseSem)
    {
      BaseType_t hpw = pdFALSE;
      xSemaphoreGiveFromISR(s_pulseSem, &hpw);
      portYIELD_FROM_ISR(hpw);
    }
  }
}

void pulseSourceBegin(SemaphoreHandle_t sem)
{
  s_pulseSem = sem;

#ifdef PULSE_DISABLE_EXTVCC
  digitalWrite(EXT_VCC, LOW);                       // reed needs no sensor supply
#endif
#ifdef PULSE_PULLUP_PSEL
  nrf_gpio_cfg_input(PULSE_PULLUP_PSEL, NRF_GPIO_PIN_PULLUP); // idle level for reed
#endif

  NRF_LPCOMP->ENABLE    = LPCOMP_ENABLE_ENABLE_Disabled;

  NRF_LPCOMP->PSEL      = (PULSE_AIN       << LPCOMP_PSEL_PSEL_Pos);
  NRF_LPCOMP->REFSEL    = (LPCOMP_REF_DIV  << LPCOMP_REFSEL_REFSEL_Pos);
  NRF_LPCOMP->ANADETECT = (PULSE_ANADETECT << LPCOMP_ANADETECT_ANADETECT_Pos);

#if !defined(LPCOMP_HYST) || (LPCOMP_HYST)
  NRF_LPCOMP->HYST = (LPCOMP_HYST_HYST_Enabled << LPCOMP_HYST_HYST_Pos);
#endif

  NRF_LPCOMP->EVENTS_READY = 0;
  NRF_LPCOMP->EVENTS_DOWN  = 0;
  NRF_LPCOMP->EVENTS_UP    = 0;
  NRF_LPCOMP->EVENTS_CROSS = 0;

#if (PULSE_ANADETECT == LPCOMP_ANADETECT_ANADETECT_Up)
  NRF_LPCOMP->INTENSET = (LPCOMP_INTENSET_UP_Set   << LPCOMP_INTENSET_UP_Pos);
#else
  NRF_LPCOMP->INTENSET = (LPCOMP_INTENSET_DOWN_Set << LPCOMP_INTENSET_DOWN_Pos);
#endif

  NVIC_SetPriority(LPCOMP_IRQn, 6);                 // avoid SoftDevice levels 0,1,4
  NVIC_ClearPendingIRQ(LPCOMP_IRQn);
  NVIC_EnableIRQ(LPCOMP_IRQn);

  NRF_LPCOMP->ENABLE      = LPCOMP_ENABLE_ENABLE_Enabled;
  NRF_LPCOMP->TASKS_START = 1;
  while (NRF_LPCOMP->EVENTS_READY == 0) { /* wait for comparator ready */ }
}
