#include "common.h"
#include "tasks/display.h"
#include "config/config.h"
#include "config/debug_level.h"
#include <NTPClient.h>
#include <WiFiUdp.h>
#include "classes/SeplosComm.h"  // For SeplosBMSData structure
#include "tasks/fetch-time-from-ntp.h"  // timeClient

// Forward declaration to avoid circular include
struct APIconfig;
extern struct APIconfig ems_apiconfig;
extern QueueHandle_t batteryCloudDataQueue;
extern QueueHandle_t BMSDataQueue;

#define logo_width 16
#define logo_height 16
const uint8_t img_wifi[] PROGMEM = {
  0x00, 0x00, 0x00, 0x00, 0xC0, 0x03, 0xF8, 0x1F, 0xFE, 0x7F, 0x1F, 0xF8, 
  0xC6, 0x63, 0xF0, 0x0F, 0xF8, 0x1F, 0x10, 0x08, 0xC0, 0x03, 0xC0, 0x03, 
  0x80, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
  };

const uint8_t img_cloud[] PROGMEM = {
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x0F, 0xC0, 0x1F, 0xF8, 0x1F, 
  0xFC, 0x1F, 0xFE, 0x7F, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFE, 0x7F, 
  0xFC, 0x3F, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

const uint8_t img_solar[] PROGMEM = {
	0x00, 0x00, 0xA0, 0x05, 0xE0, 0x07, 0x60, 0x06, 0x30, 0x0C, 0xFC, 0x3F, 
  0xFC, 0x3F, 0x26, 0x64, 0xA6, 0x65, 0xA6, 0x65, 0x07, 0xE0, 0xB7, 0xED, 
  0xFF, 0xFF, 0xFF, 0xFF, 0xC0, 0x07, 0xE0, 0x07,
};

const uint8_t img_meter[] PROGMEM = {
	0x00, 0x00, 0x40, 0x02, 0xE0, 0x07, 0xF8, 0x1F, 0xFC, 0x3F, 0xFC, 0x3F, 
  0xFE, 0x77, 0xFE, 0x7B, 0x7C, 0x3E, 0x7E, 0x7E, 0xFE, 0x7F, 0xFE, 0x7F, 
  0x1C, 0x38, 0xE8, 0x17, 0xE0, 0x07, 0x00, 0x00,
};

// Generic 16x16 battery icons (very similar to OS/phone style)
// Empty battery: clear rectangular outline with small terminal on the right
const uint8_t img_battery_empty[] PROGMEM = {
  0x03, 0xC0,  // ..####......
  0x07, 0xE0,  // .######.....
  0x0C, 0x30,  // ##....##....
  0x18, 0x18,  // #......#....
  0x10, 0x08,  // #.......#...
  0x10, 0x08,  // #.......#...
  0x10, 0x08,  // #.......#...
  0x10, 0x08,  // #.......#...
  0x10, 0x78,  // #....####...
  0x10, 0x48,  // #....#..#...
  0x10, 0x48,  // #....#..#...
  0x10, 0x78,  // #....####...
  0x18, 0x18,  // #......#....
  0x0C, 0x30,  // ##....##....
  0x07, 0xE0,  // .######.....
  0x03, 0xC0   // ..####......
};

// Full battery: same outline, filled interior
const uint8_t img_battery_full[] PROGMEM = {
  0x03, 0xC0,
  0x07, 0xE0,
  0x0F, 0xF0,
  0x1F, 0xF8,
  0x1F, 0xF8,
  0x1F, 0xF8,
  0x1F, 0xF8,
  0x1F, 0xF8,
  0x1F, 0xF8,
  0x1F, 0xF8,
  0x1F, 0xF8,
  0x1F, 0xF8,
  0x1F, 0xF8,
  0x0F, 0xF0,
  0x07, 0xE0,
  0x03, 0xC0
};

// API Status Icons (16x16 pixels)
const uint8_t img_api_connected[] PROGMEM = {
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

const uint8_t img_api_error[] PROGMEM = {
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

const uint8_t img_api_pending[] PROGMEM = {
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

const uint8_t img_api_disconnected[] PROGMEM = {
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 
  0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

// API Status tracking (struct + extern in display.h)
APIStatus apiStatus = {0, 0, 0, 0, 0, "", "", false, 0};  // Define the variable

// API Status tracking functions
void updateAPIStatus(bool isRequest, bool isSuccess, String operation, String error) {
  if (isRequest) {
    apiStatus.lastRequestTime = millis();
    apiStatus.requestCount++;
    apiStatus.pendingRequests++;
    apiStatus.lastOperation = operation;
  } else {
    apiStatus.lastResponseTime = millis();
    apiStatus.pendingRequests = max(0, apiStatus.pendingRequests - 1);
    apiStatus.isConnected = isSuccess;
    
    if (isSuccess) {
      apiStatus.errorCount = 0;
      apiStatus.lastError = "";
      apiStatus.retryCount = 0;
    } else {
      apiStatus.errorCount++;
      apiStatus.lastError = error;
      apiStatus.retryCount++;
    }
  }
}

String getAPIStatusText() {
  unsigned long timeSinceLastRequest = millis() - apiStatus.lastRequestTime;
  unsigned long timeSinceLastResponse = millis() - apiStatus.lastResponseTime;
  
  if (apiStatus.pendingRequests > 0) {
    return "API: " + apiStatus.lastOperation + "...";
  } else if (apiStatus.isConnected && timeSinceLastResponse < 60000) {
    return "API: Connected";
  } else if (apiStatus.errorCount > 0) {
    return "API: Error (" + String(apiStatus.errorCount) + ")";
  } else {
    return "API: Disconnected";
  }
}

const uint8_t* getAPIStatusIcon() {
  if (apiStatus.pendingRequests > 0) {
    return img_api_pending;
  } else if (apiStatus.isConnected && (millis() - apiStatus.lastResponseTime) < 60000) {
    return img_api_connected;
  } else if (apiStatus.errorCount > 0) {
    return img_api_error;
  } else {
    return img_api_disconnected;
  }
}

// Map Sofar operational_state register (0x0404) to a short human-readable label.
String getInverterStateText(uint16_t state) {
  switch (state) {
    case 0: return "Standby";
    case 1: return "Check";
    case 2: return "Grid";
    case 3: return "EPS";
    case 4: return "Fault";
    case 5: return "P-Fault";
    case 6: return "Upgrade";
    case 7: return "SelfChg";
    case 8: return "SVG";
    case 9: return "PID";
    default: return "?";
  }
}

SSD1306Wire display(0x3c, SDA, SCL);
  //  SSD1306Wire display(0x3c,21,22); 
    OLEDDisplayUi ui     ( &display );

volatile unsigned long lastDebugButtonPress = 0;
 
void mainOverlay(OLEDDisplay *display, OLEDDisplayUiState* state) {
  // Status icons at top (left to right)
  int iconX = 0;
  
  // WiFi status icon
  if(WiFi.status() == WL_CONNECTED){
    display->drawXbm(iconX, 0, logo_width, logo_height, img_wifi);
    iconX += 18;
  }

  // Cloud/API status using cloud icon
  bool cloudOk = apiStatus.isConnected && (millis() - apiStatus.lastResponseTime) < 60000;
  display->drawXbm(iconX, 0, logo_width, logo_height, img_cloud);
  // If cloud not OK, draw a small '!' just after the icon
  if (!cloudOk) {
    display->setTextAlignment(TEXT_ALIGN_LEFT);
    display->setFont(ArialMT_Plain_10);
    display->drawString(iconX + logo_width + 2, 2, "!");
  }
  iconX += 18;

  // Inverter status using battery icon (based on recent inverterData timestamp)
  bool inverterOk = (inverterData.timestamp > 0) && ((millis() - inverterData.timestamp) < 60000);
  // Draw a classic battery shape using primitives so it is crisp on all displays
  int battX = iconX;
  int battY = 2;
  int battW = 12;  // body width
  int battH = 8;   // body height
  int termW = 2;   // terminal width

  // Battery body outline
  display->drawRect(battX, battY, battW, battH);
  // Battery terminal on the right
  display->drawRect(battX + battW, battY + 2, termW, battH - 4);

  // If inverter is OK, fill interior to show "charged"
  if (inverterOk) {
    display->fillRect(battX + 2, battY + 2, battW - 4, battH - 4);
  } else {
    // If inverter not OK, draw '!' just after the icon
    display->setTextAlignment(TEXT_ALIGN_LEFT);
    display->setFont(ArialMT_Plain_10);
    display->drawString(battX + battW + termW + 2, battY, "!");
  }

  iconX += battW + termW + 6;
  
  // Debug mode indicator (only when API debug level >= 2)
  if (g_api_debug_level >= 2) {
    display->drawString(iconX, 2, "D");
    iconX += 12;
  }

  // Time display (right aligned, small text)
  display->setTextAlignment(TEXT_ALIGN_RIGHT);
  display->setFont(ArialMT_Plain_10);
  String timeStr = timeClient.getFormattedTime();
  if (timeStr.length() >= 5) {
    display->drawString(128, 2, timeStr.substring(0, 5));  // Show only HH:MM
  }
  
  // Pending/Error count only in debug (level >= 2)
  if (g_api_debug_level >= 2) {
    if (apiStatus.pendingRequests > 0) {
      display->setTextAlignment(TEXT_ALIGN_RIGHT);
      display->setFont(ArialMT_Plain_10);
      display->drawString(128, 14, String(apiStatus.pendingRequests));
    } else if (apiStatus.errorCount > 0) {
      display->setTextAlignment(TEXT_ALIGN_RIGHT);
      display->setFont(ArialMT_Plain_10);
      display->drawString(128, 14, "E" + String(apiStatus.errorCount));
    }
  }
}

// utility function for digital clock display: prints leading 0
String twoDigits(int digits) {
    if (digits < 10) {
        return '0' + String(digits);
    } else {
        return String(digits);
    }
}


void drawMeterdata(OLEDDisplay *display, OLEDDisplayUiState* state, int16_t x, int16_t y) {
  
if (meterdata_obj.lastvalue + 10000 > millis()){
  display->setTextAlignment(TEXT_ALIGN_CENTER);
   display->setFont(ArialMT_Plain_16);
   char buffer[40];
   sprintf(buffer,"%4.0fW",meterdata_obj.pt);
   display->drawString(x + 70, y + 30, String(buffer));    
   display->setFont(ArialMT_Plain_10);
   sprintf(buffer,"%4.0fW %4.0fW %4.0fW",meterdata_obj.pa,meterdata_obj.pb,meterdata_obj.pc);
  display->drawString(x + 70, y + 50, String(buffer)); 
  
} else {
  display->setTextAlignment(TEXT_ALIGN_CENTER);
   display->setFont(ArialMT_Plain_10);
   display->drawString(x + 79, y + 32, "No Meterdata");  
};
// Draw meter icon slightly above bottom to avoid stray bottom line
display->drawXbm(x + 5, y + 48, logo_width,logo_height, img_meter);
}

/**
 * Standard view: Action (charge/discharge + power), Solar power, Setpoint from cloud.
 * Shown when g_api_debug_level <= 1 (serial 'd'/'v' to cycle to level 2 for full debug screens).
 */
void drawStandardView(OLEDDisplay *display, OLEDDisplayUiState* state, int16_t x, int16_t y) {
  char buffer[32];
  bool invOk = (inverterData.timestamp > 0) && ((millis() - inverterData.timestamp) < 60000);
  float batW = inverterData.battery_power;
  float solarW = inverterData.solarpv1_pwr + inverterData.solarpv2_pwr;
  float gridW = inverterData.grid_power;

  // Line 1 (big): battery flow direction + power (^=charge, v=discharge, -=idle)
  display->setTextAlignment(TEXT_ALIGN_LEFT);
  display->setFont(ArialMT_Plain_16);
  const char* arrow = (batW > 0) ? "v" : (batW < 0) ? "^" : "-";
  sprintf(buffer, "%s %4.0fW", arrow, (float)fabs(batW));
  display->drawString(x + 0, y + 12, String(buffer));

  // Line 1 (right): inverter operational state (Standby / Grid / Fault / ...)
  display->setFont(ArialMT_Plain_10);
  display->setTextAlignment(TEXT_ALIGN_RIGHT);
  display->drawString(x + 128, y + 15, invOk ? getInverterStateText(inverterData.operational_state) : "No INV");

  // Line 2: live SOC + grid power
  display->setTextAlignment(TEXT_ALIGN_LEFT);
  if (invOk) {
    sprintf(buffer, "SOC %d%%  Grid %4.0fW", inverterData.battery_soc, gridW);
  } else {
    sprintf(buffer, "SOC --  Grid --");
  }
  display->drawString(x + 0, y + 30, String(buffer));

  // Line 3: solar power
  sprintf(buffer, "Solar %4.0fW", solarW);
  display->drawString(x + 0, y + 42, String(buffer));

  // Line 4: API request vs. applied setpoint after anti-flapping stabilization.
  if (uxQueueMessagesWaiting(batteryCloudDataQueue) > 0
      && xQueuePeek(batteryCloudDataQueue, &batteryCloudData, (TickType_t) 10) == pdPASS
      && batteryCloudData.timestamp + 60000 > millis()) {
    sprintf(buffer, "API%+.0f App%+.0f", batteryCloudData.calc_batteryload, batteryCloudData.requested_batteryload);
    display->drawString(x + 0, y + 54, String(buffer));
  } else {
    display->drawString(x + 0, y + 54, "Set --");
  }
}

void drawCloudData(OLEDDisplay *display, OLEDDisplayUiState* state, int16_t x, int16_t y) {
  display->setTextAlignment(TEXT_ALIGN_LEFT);
  
  if (uxQueueMessagesWaiting(batteryCloudDataQueue) > 0) {
    if (xQueuePeek(batteryCloudDataQueue, &batteryCloudData, (TickType_t) 10) == pdPASS) {
      if (batteryCloudData.timestamp + 60000 > millis()) {
        char buffer[40];
        
        // Line 1: SOC status (prominent)
        display->setFont(ArialMT_Plain_16);
        sprintf(buffer, "%d%% → %d%%", batteryCloudData.c_soc, batteryCloudData.d_soc);
        display->drawString(x + 0, y + 18, String(buffer));
        
        // Remaining lines in smaller font with extra spacing
        display->setFont(ArialMT_Plain_10);
        
        // Line 2: Battery power
        sprintf(buffer, "Bat: %4.0f Wh", batteryCloudData.calc_batteryload);
        display->drawString(x + 0, y + 38, String(buffer));
        
        // Line 3: Grid power and quarter-hour
        sprintf(buffer, "Grid: %4.0fW  Q%d", batteryCloudData.calc_gridload, batteryCloudData.quarter_hour_period);
        display->drawString(x + 0, y + 52, String(buffer));
        
      } else {
        display->setTextAlignment(TEXT_ALIGN_CENTER);
        display->drawString(x + 64, y + 32, "No data");  
      }
    }
  } else {
    display->setTextAlignment(TEXT_ALIGN_CENTER);
    display->drawString(x + 64, y + 32, "Init...");  
  }
}

void drawInverterdata(OLEDDisplay *display, OLEDDisplayUiState* state, int16_t x, int16_t y) {
 
 display->setTextAlignment(TEXT_ALIGN_CENTER);
   display->setFont(ArialMT_Plain_10);
   
  display->drawString(x + 79, y + 32, String(millis()));
  // Draw meter icon slightly above bottom to avoid stray bottom line
  display->drawXbm(x + 10, y + 48, logo_width,logo_height, img_meter);

}

void drawBatteryData(OLEDDisplay *display, OLEDDisplayUiState* state, int16_t x, int16_t y) {
  display->setTextAlignment(TEXT_ALIGN_LEFT);
  
  char buffer[40];
  bool hasData = false;
  
  // Try to get Seplos BMS data first (most detailed)
  SeplosBMSData bmsData;
  if (BMSDataQueue != NULL && uxQueueMessagesWaiting(BMSDataQueue) > 0) {
    if (xQueuePeek(BMSDataQueue, &bmsData, (TickType_t) 10) == pdPASS) {
      if (bmsData.connected && (millis() - bmsData.lastUpdate) < 120000) {
        hasData = true;
        
        // Line 1: SOC (prominent) and SOH
        display->setFont(ArialMT_Plain_16);
        sprintf(buffer, "SOC %d%%", bmsData.soc);
        display->drawString(x + 0, y + 18, String(buffer));
        
        display->setFont(ArialMT_Plain_10);
        sprintf(buffer, "SOH:%d%%", bmsData.soh);
        display->drawString(x + 0, y + 34, String(buffer));
        
        // Line 2: Voltage and Current
        sprintf(buffer, "V:%.1fV I:%.1fA", bmsData.totalVoltage, bmsData.current);
        display->drawString(x + 0, y + 46, String(buffer));
        
        // Line 3: Temperature and Cycles (compact)
        sprintf(buffer, "T:%.1fC  Cyc:%d", bmsData.tempAvg, bmsData.cycles);
        display->drawString(x + 0, y + 58, String(buffer));
        
        // Right side: Status indicators
        display->setTextAlignment(TEXT_ALIGN_RIGHT);
        String status = "";
        if (bmsData.charging) status = "CHG";
        else if (bmsData.discharging) status = "DIS";
        else status = "IDL";
        if (bmsData.protection) status += " PROT";
        display->drawString(x + 128, y + 18, status);
        
        // Capacity info
        sprintf(buffer, "%.1f/%.1fAh", bmsData.capacityRemaining, bmsData.capacityTotal);
        display->drawString(x + 128, y + 34, String(buffer));
      }
    }
  }
  
  // Fallback to inverter battery data if BMS data not available
  if (!hasData && inverterData.timestamp > 0 && (millis() - inverterData.timestamp) < 60000) {
    hasData = true;
    
    // Line 1: SOC and SOH
    sprintf(buffer, "SOC:%d%%", inverterData.battery_soc);
    if (inverterData.battery_soh > 0) {
      sprintf(buffer + strlen(buffer), " SOH:%d%%", inverterData.battery_soh);
    }
    display->drawString(x + 0, y + 15, String(buffer));
    
    // Line 2: Voltage and Current
    if (inverterData.battery_voltage > 0) {
      sprintf(buffer, "V:%.1fV", inverterData.battery_voltage);
      if (inverterData.battery_current != 0) {
        sprintf(buffer + strlen(buffer), " I:%.1fA", inverterData.battery_current);
      }
      display->drawString(0, 27, String(buffer));
    }
    
    // Line 3: Power
    if (inverterData.battery_power != 0) {
      sprintf(buffer, "P:%4.0fW", inverterData.battery_power);
      display->drawString(0, 39, String(buffer));
    }
    
    // Line 4: Temperature and Cycles
    if (inverterData.battery_temp != 0 || inverterData.battery_cycles > 0) {
      sprintf(buffer, "");
      if (inverterData.battery_temp != 0) {
        sprintf(buffer, "T:%.1fC", inverterData.battery_temp);
      }
      if (inverterData.battery_cycles > 0) {
        if (strlen(buffer) > 0) sprintf(buffer + strlen(buffer), " ");
        sprintf(buffer + strlen(buffer), "Cyc:%d", inverterData.battery_cycles);
      }
      display->drawString(0, 51, String(buffer));
    }
    
    // Right side: Status
    display->setTextAlignment(TEXT_ALIGN_RIGHT);
    String status = "";
    if (inverterData.battery_power > 0) status = "DIS";
    else if (inverterData.battery_power < 0) status = "CHG";
    else status = "IDL";
    display->drawString(x + 128, y + 15, status);
  }
  
  // If no battery data available
  if (!hasData) {
    display->setTextAlignment(TEXT_ALIGN_CENTER);
    display->drawString(x + 64, y + 32, "No battery data");
  }
}

void drawAPIStatus(OLEDDisplay *display, OLEDDisplayUiState* state, int16_t x, int16_t y) {
  display->setFont(ArialMT_Plain_10);
  display->setTextAlignment(TEXT_ALIGN_LEFT);
  
  char buffer[40];
  
  // Line 1: API status code
  String statusCode = "";
  if (apiStatus.pendingRequests > 0) {
    statusCode = "P:" + apiStatus.lastOperation;
  } else if (apiStatus.isConnected && (millis() - apiStatus.lastResponseTime) < 60000) {
    statusCode = "OK";
  } else if (apiStatus.errorCount > 0) {
    statusCode = "ERR:" + String(apiStatus.errorCount);
  } else {
    statusCode = "OFF";
  }
  display->drawString(x + 0, y + 15, "API: " + statusCode);
  
  // Line 2: Last operation (truncated if too long)
  if (apiStatus.lastOperation.length() > 0) {
    String op = apiStatus.lastOperation;
    if (op.length() > 15) op = op.substring(0, 12) + "...";
    display->drawString(x + 0, y + 27, "Op: " + op);
  }
  
  // Line 3: Statistics (compact)
  sprintf(buffer, "R:%d E:%d", apiStatus.requestCount, apiStatus.errorCount);
  display->drawString(x + 0, y + 39, String(buffer));
  
  // Line 4: Last error (if any, truncated)
  if (apiStatus.lastError.length() > 0) {
    String err = apiStatus.lastError;
    if (err.length() > 18) err = err.substring(0, 15) + "...";
    display->drawString(x + 0, y + 51, "E:" + err);
  }
}

// Display frames: Cloud Data, Battery Data, API Status (used when debug level >= 2)
FrameCallback frames[] = { drawCloudData, drawBatteryData, drawAPIStatus };
// Standard view: single frame with Action, Solar, Setpoint (used when debug level <= 1)
FrameCallback framesStandard[] = { drawStandardView };
OverlayCallback overlays[] = { mainOverlay };


void displayUITask(void * parameter){
        static int lastDisplayDebugLevel = -1;
        for(;;){
         // Switch frames when API debug level changes (serial 'd'/'v')
         if (g_api_debug_level != lastDisplayDebugLevel) {
           lastDisplayDebugLevel = g_api_debug_level;
           if (g_api_debug_level >= 2) {
             ui.setFrames(frames, 3);
           } else {
             ui.setFrames(framesStandard, 1);
           }
         }
         ui.update();
         vTaskDelay( 1000 / portTICK_PERIOD_MS);
        }
}

// Button interrupt handler for debug mode toggle (cycles g_api_debug_level)
void IRAM_ATTR debugButtonISR() {
  unsigned long now = millis();
  if (now - lastDebugButtonPress > DEBUG_BUTTON_DEBOUNCE_MS) {
    lastDebugButtonPress = now;
    g_api_debug_level = (g_api_debug_level + 1) % 3;
  }
}


 void displaySetup(){
   // Initialize the display
  display.init();
  // Flip vertically so the yellow band is at the top (for status icons)
  display.flipScreenVertically();
  
      ui.setTargetFPS(5);
      ui.disableAllIndicators();
      ui.setFrames(frames, 3);  // Cloud Data, Battery Data, API Status
      ui.setOverlays(overlays, 1);
      ui.setTimePerFrame(8000);  // 8 seconds per frame
      ui.init();
      display.display();
      ui.setTimePerTransition(0);
      ui.update();
      
      // Create display update task
       xTaskCreate(
      displayUITask,           // Task function
      "displayUITask",               // Task name
      8192,                  // Stack size (bytes)
      NULL,                   // Task parameter
      2,                    // Task priority
      NULL                  // Task handle
    );
    
        // Debug button (BOOT, GPIO0): ISR instead of a 50ms polling task
    pinMode(DEBUG_BUTTON_PIN, INPUT_PULLUP);
    attachInterrupt(digitalPinToInterrupt(DEBUG_BUTTON_PIN), debugButtonISR, FALLING);
      
      Console0.printf("%d [DISPLAY] Display initialized\n",millis());
      Console0.printf("%d [DISPLAY] BOOT button (GPIO%d): cycle debug level (0/1/2)\n", millis(), DEBUG_BUTTON_PIN);

    }

        
        
    

    
  

