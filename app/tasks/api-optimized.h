#ifndef TASK_API_OPTIMIZED
#define TASK_API_OPTIMIZED

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "config/enums.h"

// Response cache for API quarter-hour responses
struct CachedResponse {
    unsigned long timestamp;
    String data;
    bool valid;
    int quarterHourPeriod;
};

// Defined in api-optimized.cpp
extern QueueHandle_t batteryCloudDataQueue;
extern QueueHandle_t APIUpdateQueue;  // Queue for API update requests

#if NTP_TIME_SYNC_ENABLED == true
#include <NTPClient.h>
extern NTPClient timeClient;
#endif

// Global API config (defined in globals.cpp)
extern APIconfig ems_apiconfig;

// Public entry points (bodies in api-optimized.cpp)
void setupAPIConfig();
void update(int SOC);
String getnextQuarterHour();
bool auth();
bool adopt();

#endif // TASK_API_OPTIMIZED
