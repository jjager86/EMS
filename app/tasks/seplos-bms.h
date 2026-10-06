#ifndef TASK_SEPLOS_BMS
#define TASK_SEPLOS_BMS

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "config/enums.h"
#include "classes/SeplosComm.h"

// Defined in seplos-bms.cpp
extern QueueHandle_t BMSDataQueue;
void setup_SeplosBMS();
void SeplosBMSTask(void *parameter);

#endif  // TASK_SEPLOS_BMS
