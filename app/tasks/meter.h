#ifndef TASK_METER
#define TASK_METER

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "config/enums.h"

// DTSU666 3-phase Modbus meter client — populates the global meterdata_obj
// (pt/pa/pb/pc, import positive). Defined in meter.cpp.
void setup_Meter();
void meterTask(void *parameter);

#endif  // TASK_METER
