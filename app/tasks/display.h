#ifndef TASK_DISPLAY
#define TASK_DISPLAY

#include "common.h"
#include "SSD1306Wire.h"
#include "OLEDDisplayUi.h"

// API Status tracking (instance + helpers defined in display.cpp)
struct APIStatus {
  unsigned long lastRequestTime;
  unsigned long lastResponseTime;
  int requestCount;
  int errorCount;
  int pendingRequests;
  String lastError;
  String lastOperation;
  bool isConnected;
  int retryCount;
};

extern APIStatus apiStatus;

void updateAPIStatus(bool isRequest, bool isSuccess, String operation, String error = "");
String getAPIStatusText();
const uint8_t* getAPIStatusIcon();
String getInverterStateText(uint16_t state);

void displaySetup();

#endif  // TASK_DISPLAY
