#ifndef GLOBALS_H
#define GLOBALS_H

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>

#include "config/enums.h"
#include "classes/SofarComm-def.h"   // struct inverterdata

// Shared state — defined once in globals.cpp, declared here.
// Never define globals in headers (the old header.h 'static' pattern
// created per-translation-unit copies).
extern inverterdata inverterData;
extern batteryclouddata batteryCloudData;
extern meterdata meterdata_obj;
extern bool wifi_laststatus;
extern APIconfig ems_apiconfig;
extern int g_api_debug_level;

// Control-loop derived state — written only by the battery-control task,
// read by API task and display. Guard: controlStateMutex.
extern ControlState controlState;
extern SemaphoreHandle_t controlStateMutex;

// RS485 bus mutexes — one per physical bus (Sofar RX16/TX17,
// Seplos RX34/TX35, DTSU666 meter RX19/TX18). Created in setup()
// BEFORE any task starts. Take with BusLock (rs485_lock.h).
extern SemaphoreHandle_t sofarBusMutex;
extern SemaphoreHandle_t seplosBusMutex;
extern SemaphoreHandle_t meterBusMutex;

#endif  // GLOBALS_H
