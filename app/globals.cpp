#include "globals.h"

inverterdata inverterData;
batteryclouddata batteryCloudData;
meterdata meterdata_obj;
bool wifi_laststatus = false;
APIconfig ems_apiconfig;
int g_api_debug_level = 1;

// Control-loop derived state (writer: battery-control task)
ControlState controlState = {0, 0, 0, 0.0f, 0.0f, 0, 0};
SemaphoreHandle_t controlStateMutex = NULL;

// RS485 bus mutexes — created in setup() before any task starts
SemaphoreHandle_t sofarBusMutex = NULL;
SemaphoreHandle_t seplosBusMutex = NULL;
SemaphoreHandle_t meterBusMutex = NULL;
