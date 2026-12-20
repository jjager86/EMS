#include "common.h"
#include "config/debug_level.h"

#include "tasks/fetch-time-from-ntp.h"
#include "tasks/wifi-connection.h"
#include "tasks/sofarcomm.h"
#include "tasks/api-optimized.h"
// MQTT disabled - using API only
#include "tasks/display.h"
#include "tasks/seplos-bms.h"
#include "tasks/meter.h"
#include "tasks/websrv.h"

void setup() {
    #if DEBUG == true
      Console0.begin(115200);
    #endif

    // ----------------------------------------------------------------
    // Create shared synchronization primitives BEFORE any task starts.
    // ----------------------------------------------------------------
    sofarBusMutex  = xSemaphoreCreateBinary();
    seplosBusMutex = xSemaphoreCreateBinary();
    meterBusMutex  = xSemaphoreCreateBinary();
    controlStateMutex = xSemaphoreCreateMutex();
    if (sofarBusMutex == NULL || seplosBusMutex == NULL ||
        meterBusMutex == NULL || controlStateMutex == NULL) {
        Console0.printf("%d [MAIN] FATAL: failed to create bus mutexes\n", millis());
        while (true) { delay(1000); }
    }
    // xSemaphoreCreateBinary starts taken (empty); give once so first taker succeeds
    xSemaphoreGive(sofarBusMutex);
    xSemaphoreGive(seplosBusMutex);
    xSemaphoreGive(meterBusMutex);

    // ----------------------------------------------------------------
    // TASK: Connect to WiFi & keep the connection alive.
    // ----------------------------------------------------------------
    xTaskCreatePinnedToCore(
      keepWiFiAlive,
      "keepWiFiAlive",  // Task name
      5000,            // Stack size (bytes)
      NULL,             // Parameter
      1,                // Task priority
      NULL,             // Task handle
      ARDUINO_RUNNING_CORE
    );

    // ----------------------------------------------------------------
    // TASK: update time from NTP server.
    // ----------------------------------------------------------------
    #if NTP_TIME_SYNC_ENABLED == true
      xTaskCreate(
        fetchTimeFromNTP,
        "Update NTP time",
        8192,            // Stack size (bytes)
        NULL,             // Parameter
        5,                // Task priority
        NULL              // Task handle
      );
    #endif

    // ----------------------------------------------------------------
    // TASK: Monitor Seplos BMSes via RS485
    // ----------------------------------------------------------------
    xTaskCreatePinnedToCore(
      SeplosBMSTask,
      "SeplosBMS",  // Task name
      8192,         // Stack size (bytes)
      NULL,         // Parameter
      2,            // Task priority
      NULL,         // Task handle
      ARDUINO_RUNNING_CORE
    );

    setupAPIConfig();
    setup_SofarComm();
    displaySetup();
    setup_SeplosBMS();
    setup_Meter();
    setup_WebServer();   // web UI (status/settings/OTA) — task waits for WiFi internally
    Console0.startTelnetTask(TELNET_PORT);  // LAN log mirror (password = OTA password)

    Console0.printf("%d [MAIN] All tasks are initialized\n",millis());
    Console0.printf("%d [MAIN] Serial: press 'd' or 'v' to cycle API debug (0=min 1=normal 2=verbose)\n", millis());
    Console0.printf("%d [MAIN] Telnet debug console on port %u (LAN cleartext; OTA password)\n",
                    millis(), (unsigned)TELNET_PORT);
}

void processSerialDebugCommand(void) {
  if (!Console0.available()) return;
  char c = Console0.read();
  if (c == 'd' || c == 'v' || c == 'D' || c == 'V') {
    g_api_debug_level = (g_api_debug_level + 1) % 3;
    Console0.printf("%lu [DEBUG] API log level: %d (0=minimal 1=normal 2=verbose)\n",
                    (unsigned long)millis(), g_api_debug_level);
  }
}

void loop() {
  processSerialDebugCommand();
  delay(150);
}
