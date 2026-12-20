#ifndef COMMON_H
#define COMMON_H

// Umbrella includes + Console0 + shared-state externs.
// No definitions here (see globals.h/.cpp) — included by every module.

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <SoftwareSerial.h>
#include <WiFi.h>

#include "config/config.h"
#include "config/enums.h"
#include "config/queueDefinitions.h"
#include "globals.h"
#include "classes/diag-console.h"

// Console0 is DiagConsole: UART + optional Telnet mirror + log ring.

#endif  // COMMON_H
