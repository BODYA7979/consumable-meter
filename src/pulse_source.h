#ifndef PULSE_SOURCE_H
#define PULSE_SOURCE_H

#include <FreeRTOS.h>
#include <semphr.h>

// Configure the wake source (LPCOMP, per meter_config.h) and arm its interrupt.
// The ISR gives `sem` from interrupt context to wake the blocked loop task.
void pulseSourceBegin(SemaphoreHandle_t sem);

#endif // PULSE_SOURCE_H
