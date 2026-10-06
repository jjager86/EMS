#ifndef TASK_SOFARCOMM_1
#define TASK_SOFARCOMM_1

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

// Compile-time inverter driver selection (config.h): 0 = Sofar, 1 = Deye
#if INVERTER_DRIVER_DEYE
#include "classes/DeyeComm-rtos.h"
// Inverter configuration from inventory
struct InverterConfig {
    int id;
    uint8_t modbusAddress;
    String name;
    bool enabled;
};
// Defined in sofarcomm.cpp
extern DeyeComm Inverter1;
#else
#include "classes/SofarComm-rtos.h"
// Inverter configuration from inventory
struct InverterConfig {
    int id;
    uint8_t modbusAddress;
    String name;
    bool enabled;
};
// Defined in sofarcomm.cpp
extern SofarComm SofarInv1;
#endif

extern QueueHandle_t batteryCloudDataQueue;
extern QueueHandle_t APIUpdateQueue;

void setup_SofarComm();

#endif  // TASK_SOFARCOMM_1
