#ifndef TASK_FETCH_TIME_NTP
#define TASK_FETCH_TIME_NTP

#if NTP_TIME_SYNC_ENABLED == true
#include <NTPClient.h>

// Defined in fetch-time-from-ntp.cpp
extern NTPClient timeClient;
void fetchTimeFromNTP(void *parameter);

#endif  // NTP_TIME_SYNC_ENABLED
#endif  // TASK_FETCH_TIME_NTP
