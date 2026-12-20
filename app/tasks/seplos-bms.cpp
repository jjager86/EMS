#include "common.h"
#include "tasks/seplos-bms.h"
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include "tasks/https-lock.h"

// External declarations
extern APIconfig ems_apiconfig;

// RS485 Serial port for Seplos BMS (ESPSoftwareSerial)
#define SEPLOS_BMS_RX_PIN 34
#define SEPLOS_BMS_TX_PIN 35
static EspSoftwareSerial::UART SeplosBMSSerial;
bool SeplosBMSSerialClaimed = false;

// BMS Configuration
#define MAX_BMS_COUNT 8
static BMSConfig bmsConfigs[MAX_BMS_COUNT];
static uint8_t bmsCount = 0;
static SeplosComm *bmsInstances[MAX_BMS_COUNT] = {nullptr};
static bool bmsInitialized = false;

// Queue for BMS data updates
QueueHandle_t BMSDataQueue;

/**
 * Fetch inventory (inverters and batteries) from API
 * Returns true if successful, false otherwise
 */
bool fetchInventory() {
    if (WiFi.status() != WL_CONNECTED) {
        Console0.printf("%d [INVENTORY] WiFi not connected\n", millis());
        return false;
    }
    
    if (ems_apiconfig.authToken.length() == 0) {
        Console0.printf("%d [INVENTORY] No auth token available\n", millis());
        return false;
    }
    
    // Use /api/inventory endpoint which uses authenticated controller
    HttpsLock https;
    HTTPClient http;
    String url = ems_apiconfig.baseurl + "inventory";
    
    Console0.printf("%d [INVENTORY] Fetching inventory from %s\n", millis(), url.c_str());
    
    http.begin(url);
    http.addHeader("Content-Type", "application/json");
    http.addHeader("X-AUTHTOKEN", ems_apiconfig.authToken);
    http.setTimeout(10000);
    
    int httpCode = http.GET();
    String response = http.getString();
    http.end();
    
    if (httpCode == 200) {
        JsonDocument doc;
        DeserializationError error = deserializeJson(doc, response);
        
        if (error) {
            Console0.printf("%d [INVENTORY] JSON parse error: %s\n", millis(), error.c_str());
            return false;
        }
        
        bool success = false;
        
        // Parse batteries from inventory
        if (doc.containsKey("data") && doc["data"].is<JsonObject>()) {
            JsonObject data = doc["data"].as<JsonObject>();
            
            // Store controller ID if available
            if (data.containsKey("controller_id")) {
                ems_apiconfig.controllerId = data["controller_id"].as<int>();
            }
            
            // Parse batteries
            if (data.containsKey("batteries") && data["batteries"].is<JsonArray>()) {
                JsonArray batteries = data["batteries"].as<JsonArray>();
                bmsCount = 0;
                
                for (JsonObject battery : batteries) {
                    if (bmsCount >= MAX_BMS_COUNT) {
                        Console0.printf("%d [INVENTORY] Maximum BMS count reached\n", millis());
                        break;
                    }
                    
                    // Check if battery has rs485_address (Seplos BMS)
                    if (battery.containsKey("id") && battery.containsKey("rs485_address") && 
                        battery["rs485_address"].is<int>()) {
                        bmsConfigs[bmsCount].id = battery["id"].as<int>();
                        bmsConfigs[bmsCount].rs485Address = battery["rs485_address"].as<uint8_t>();
                        bmsConfigs[bmsCount].name = battery.containsKey("description") ? 
                            battery["description"].as<String>() : 
                            String("BMS_") + String(bmsConfigs[bmsCount].id);
                        bmsConfigs[bmsCount].enabled = battery.containsKey("status") ? 
                            (battery["status"].as<String>() == "active") : true;
                        
                        Console0.printf("%d [INVENTORY] Found BMS: ID=%d, Addr=%d, Name=%s\n", 
                                       millis(), bmsConfigs[bmsCount].id, 
                                       bmsConfigs[bmsCount].rs485Address,
                                       bmsConfigs[bmsCount].name.c_str());
                        
                        bmsCount++;
                        success = true;
                    }
                }
                
                Console0.printf("%d [INVENTORY] Loaded %d BMS configuration(s)\n", millis(), bmsCount);
            }
            
            // Parse inverters (for SofarComm configuration)
            if (data.containsKey("inverters") && data["inverters"].is<JsonArray>()) {
                JsonArray inverters = data["inverters"].as<JsonArray>();
                Console0.printf("%d [INVENTORY] Found %d inverter(s)\n", millis(), inverters.size());
                
                // Store inverter data for SofarComm setup
                // This will be used in setup_SofarComm()
                for (JsonObject inverter : inverters) {
                    if (inverter.containsKey("id") && inverter.containsKey("modbus_address") && 
                        inverter["modbus_address"].is<int>()) {
                        int invId = inverter["id"].as<int>();
                        uint8_t modbusAddr = inverter["modbus_address"].as<uint8_t>();
                        String invName = inverter.containsKey("description") ? 
                            inverter["description"].as<String>() : 
                            String("INV_") + String(invId);
                        
                        Console0.printf("%d [INVENTORY] Found Inverter: ID=%d, ModbusAddr=%d, Name=%s\n", 
                                       millis(), invId, modbusAddr, invName.c_str());
                        success = true;
                    }
                }
            }
        }
        
        return success;
    } else {
        Console0.printf("%d [INVENTORY] HTTP error %d: %s\n", millis(), httpCode, response.c_str());
        return false;
    }
}

/**
 * Fetch BMS configuration from API (legacy - now uses inventory endpoint)
 * Returns true if successful, false otherwise
 */
bool fetchBMSConfig() {
    // Use inventory endpoint instead
    return fetchInventory();
}

/**
 * Send BMS data to API
 */
void sendBMSDataToAPI(SeplosBMSData &data, int batteryId) {
    if (WiFi.status() != WL_CONNECTED) {
        return;
    }
    
    if (ems_apiconfig.authToken.length() == 0) {
        return;
    }
    
    HttpsLock https;
    HTTPClient http;
    String url = ems_apiconfig.baseurl + "batteries/" + String(batteryId) + "/soc";
    
    http.begin(url);
    http.addHeader("Content-Type", "application/json");
    http.addHeader("X-AUTHTOKEN", ems_apiconfig.authToken);
    http.setTimeout(10000);
    
    // Build JSON payload
    JsonDocument doc;
    doc["soc"] = data.soc;
    doc["soh"] = data.soh;
    doc["voltage"] = data.totalVoltage;
    doc["current"] = data.current;
    doc["cycles"] = data.cycles;
    doc["capacity_remaining"] = data.capacityRemaining;
    doc["capacity_total"] = data.capacityTotal;
    doc["cell_count"] = data.cellCount;
    doc["cell_voltage_min"] = data.cellVoltageMin;
    doc["cell_voltage_max"] = data.cellVoltageMax;
    doc["cell_voltage_avg"] = data.cellVoltageAvg;
    doc["temp_count"] = data.tempCount;
    doc["temp_min"] = data.tempMin;
    doc["temp_max"] = data.tempMax;
    doc["temp_avg"] = data.tempAvg;
    doc["charging"] = data.charging;
    doc["discharging"] = data.discharging;
    doc["protection"] = data.protection;
    doc["protection_flags"] = data.protectionFlags;
    
    // Add cell voltages array
    JsonArray cellVoltages = doc["cell_voltages"].to<JsonArray>();
    for (uint8_t i = 0; i < data.cellCount && i < SEPLOS_MAX_CELLS; i++) {
        cellVoltages.add(data.cellVoltages[i]);
    }
    
    // Add temperatures array
    JsonArray temperatures = doc["temperatures"].to<JsonArray>();
    for (uint8_t i = 0; i < data.tempCount && i < SEPLOS_MAX_TEMPS; i++) {
        temperatures.add(data.temperatures[i]);
    }
    
    String jsonBody;
    serializeJson(doc, jsonBody);
    
    int httpCode = http.POST(jsonBody);
    String response = http.getString();
    http.end();
    
    if (httpCode == 200) {
        Console0.printf("%d [BMS] Data sent to API for battery %d (SOC=%d%%)\n", 
                       millis(), batteryId, data.soc);
    } else {
        Console0.printf("%d [BMS] Failed to send data: HTTP %d\n", millis(), httpCode);
    }
}

/**
 * Initialize BMS monitoring
 */
void setup_SeplosBMS() {
    Console0.printf("%d [BMS] Initializing Seplos BMS monitoring\n", millis());
    
    // Initialize RS485 serial using ESPSoftwareSerial
    // RX pin: 34, TX pin: 35
    SeplosBMSSerial.begin(9600, EspSoftwareSerial::SWSERIAL_8N1, SEPLOS_BMS_RX_PIN, SEPLOS_BMS_TX_PIN);
    SeplosBMSSerial.enableIntTx(false);  // Disable interrupt-driven TX for RS485 compatibility
    
    Console0.printf("%d [BMS] RS485 serial initialized on RX=%d, TX=%d\n", 
                   millis(), SEPLOS_BMS_RX_PIN, SEPLOS_BMS_TX_PIN);
    
    // Create BMS data queue
    BMSDataQueue = xQueueCreate(10, sizeof(SeplosBMSData));
    if (BMSDataQueue == NULL) {
        Console0.printf("%d [BMS] Failed to create BMS data queue\n", millis());
        return;
    }
    
    bmsInitialized = true;
    Console0.printf("%d [BMS] BMS monitoring initialized\n", millis());
}

/**
 * BMS monitoring task
 */
void SeplosBMSTask(void *parameter) {
    Console0.printf("%d [BMS] BMS monitoring task started\n", millis());
    
    // Wait for WiFi and API authentication
    while (WiFi.status() != WL_CONNECTED || ems_apiconfig.authToken.length() == 0) {
        vTaskDelay(5000 / portTICK_PERIOD_MS);
    }
    
    // Delay before first HTTPS (inventory) to avoid SSL memory contention with API GETNEXTQUARTER burst
    vTaskDelay(30000 / portTICK_PERIOD_MS);
    
    // Fetch BMS configuration
    if (!fetchBMSConfig()) {
        Console0.printf("%d [BMS] Failed to fetch BMS config, retrying later\n", millis());
        vTaskDelay(30000 / portTICK_PERIOD_MS);  // Retry in 30 seconds
    }
    
    // Initialize BMS instances
    for (uint8_t i = 0; i < bmsCount; i++) {
        if (bmsConfigs[i].enabled) {
            bmsInstances[i] = new SeplosComm();
            // Signature: configure(serial, bmsAddress, bmsName, serialClaimed)
            bmsInstances[i]->configure(SeplosBMSSerial, bmsConfigs[i].rs485Address, bmsConfigs[i].name, SeplosBMSSerialClaimed);
            bmsInstances[i]->AttachConsole(Console0);
            bmsInstances[i]->start(1);  // Start on core 1
            
            Console0.printf("%d [BMS] Initialized BMS %d (addr=%d)\n", 
                           millis(), bmsConfigs[i].id, bmsConfigs[i].rs485Address);
        }
    }
    
    // Main monitoring loop
    unsigned long lastConfigFetch = 0;
    unsigned long lastDataSend = 0;
    const unsigned long CONFIG_FETCH_INTERVAL = 3600000;  // Fetch config every hour
    const unsigned long DATA_SEND_INTERVAL = 30000;        // Send data every 30 seconds
    
    for (;;) {
        // Refresh BMS configuration periodically
        if (millis() - lastConfigFetch > CONFIG_FETCH_INTERVAL) {
            Console0.printf("%d [BMS] Refreshing BMS configuration\n", millis());
            fetchBMSConfig();
            lastConfigFetch = millis();
        }
        
        // Read data from all BMSes and send to API
        if (millis() - lastDataSend > DATA_SEND_INTERVAL) {
            for (uint8_t i = 0; i < bmsCount; i++) {
                if (bmsInstances[i] != nullptr && bmsConfigs[i].enabled) {
                    SeplosBMSData data = bmsInstances[i]->getLastData();
                    
                    // Only send if data is recent (within last minute)
                    if (data.connected && (millis() - data.lastUpdate) < 60000) {
                        sendBMSDataToAPI(data, bmsConfigs[i].id);
                        // Also publish to BMSDataQueue so the OLED battery frame
                        // shows live data (previously nobody ever wrote this queue)
                        if (BMSDataQueue != NULL) {
                            xQueueOverwrite(BMSDataQueue, &data);
                        }
                    }
                }
            }
            lastDataSend = millis();
        }
        
        vTaskDelay(5000 / portTICK_PERIOD_MS);  // Check every 5 seconds
    }
}


