#include "common.h"
#include "tasks/sofarcomm.h"
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include "tasks/https-lock.h"

#include "tasks/fetch-time-from-ntp.h"

// Forward declaration to access global API configuration
extern struct APIconfig ems_apiconfig;  // defined in globals.cpp

#define MAX_INVERTER_COUNT 4

// Single inverter instance (only one serial bus)
#if INVERTER_DRIVER_DEYE
DeyeComm Inverter1;
static EspSoftwareSerial::UART SofarSerial;
static bool SofarSerialClaimed = false;
#else
SofarComm SofarInv1;
#endif

// Inverter configuration from inventory
static InverterConfig inverterConfigs[MAX_INVERTER_COUNT];
static uint8_t inverterCount = 0;

// Queue handles
QueueHandle_t batteryCloudDataQueue;
QueueHandle_t APIUpdateQueue;


/**
 * Fetch inverter configuration from API inventory
 * Returns true if successful, false otherwise
 */
bool fetchInverterConfig() {
    if (WiFi.status() != WL_CONNECTED || ems_apiconfig.authToken.length() == 0) {
        return false;
    }

    HttpsLock https;
    HTTPClient http;
    String url = ems_apiconfig.baseurl + "inventory";

    http.begin(url);
    http.addHeader("Content-Type", "application/json");
    http.addHeader("X-AUTHTOKEN", ems_apiconfig.authToken);
    http.setTimeout(5000);  // Reduced timeout for faster failure

    int httpCode = http.GET();
    String response = http.getString();
    http.end();

    if (httpCode != 200) {
        return false;
    }

    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, response);

    if (error || !doc.containsKey("data")) {
        return false;
    }

    JsonObject data = doc["data"].as<JsonObject>();

    // Store controller ID
    if (data.containsKey("controller_id")) {
        ems_apiconfig.controllerId = data["controller_id"].as<int>();
    }

    // Parse inverters
    if (!data.containsKey("inverters") || !data["inverters"].is<JsonArray>()) {
        return false;
    }

    JsonArray inverters = data["inverters"].as<JsonArray>();
    inverterCount = 0;

    for (JsonObject inverter : inverters) {
        if (inverterCount >= MAX_INVERTER_COUNT) break;

        if (inverter.containsKey("id") && inverter.containsKey("modbus_address") &&
            inverter["modbus_address"].is<int>()) {
            inverterConfigs[inverterCount].id = inverter["id"].as<int>();
            inverterConfigs[inverterCount].modbusAddress = inverter["modbus_address"].as<uint8_t>();
            inverterConfigs[inverterCount].name = inverter.containsKey("description") ?
                inverter["description"].as<String>() :
                String("INV_") + String(inverterConfigs[inverterCount].id);
            inverterConfigs[inverterCount].enabled = inverter.containsKey("status") ?
                (inverter["status"].as<String>() == "active") : true;

            inverterCount++;
        }
    }

    return inverterCount > 0;
}

// Deferred inverter bring-up waits briefly for inventory, then uses the existing
// default address if offline so local method 0 does not depend on cloud access.
static void inverterStartupTask(void *parameter) {
    // Inventory is optional for method 0. Do not wait forever for cloud auth
    // before starting local household control with the established bus defaults.
    const unsigned long startedAt = millis();
    while ((WiFi.status() != WL_CONNECTED || ems_apiconfig.authToken.length() == 0) &&
           millis() - startedAt < 30000) {
        vTaskDelay(1000 / portTICK_PERIOD_MS);
    }

    // Fetch inverter configuration from API (non-blocking, fast timeout)
    uint8_t modbusAddr = 12;  // Default modbus address
    String invName = "INV1";

    if (fetchInverterConfig()) {
        if (inverterCount > 0 && inverterConfigs[0].enabled) {
            modbusAddr = inverterConfigs[0].modbusAddress;
            invName = inverterConfigs[0].name;
            Console0.printf("%d [INVERTER] Using API config: ModbusAddr=%d, Name=%s\n",
                           millis(), modbusAddr, invName.c_str());
        }
    } else {
        Console0.printf("%d [INVERTER] Using default config: ModbusAddr=%d\n", millis(), modbusAddr);
    }

    // Configure and start inverter
#if INVERTER_DRIVER_DEYE
    Console0.printf("%d [INVERTER] Deye driver selected (compile-time)\n", millis());
    Inverter1.configure(modbusAddr, invName.c_str(), 1, SofarSerial, SofarSerialClaimed,
                        timeClient, inverterData, batteryCloudDataQueue, DEYE_GRID_POWER_INVERT);
    Inverter1.AttachConsole(Console0);
    Inverter1.start(1);
#else
    Console0.printf("%d [INVERTER] Sofar driver selected (compile-time)\n", millis());
    SofarInv1.configure(modbusAddr, invName.c_str(), 1, Serial2,
                       timeClient, inverterData, batteryCloudDataQueue);
    SofarInv1.AttachConsole(Console0);
    SofarInv1.start(1);
#endif

    Console0.printf("%d [INVERTER] Setup complete\n", millis());

    // One-shot bring-up task: FreeRTOS tasks must not return (A0=0 -> IllegalInstruction).
    vTaskDelete(NULL);
}

void setup_SofarComm() {
    // Create queues
    batteryCloudDataQueue = xQueueCreate(1, sizeof(struct batteryclouddata));
    if (batteryCloudDataQueue == NULL) {
        Console0.printf("%d [INVERTER] Failed to create batteryCloudDataQueue\n", millis());
        return;
    }

    APIUpdateQueue = xQueueCreate(1, sizeof(int));
    if (APIUpdateQueue == NULL) {
        Console0.printf("%d [INVERTER] Failed to create APIUpdateQueue\n", millis());
    }

    // Initialize serial bus (single bus for all inverters)
#if INVERTER_DRIVER_DEYE
    SofarSerial.begin(115200, EspSoftwareSerial::SWSERIAL_8N1, 16, 17);
    SofarSerial.enableIntTx(false);
#else
    Serial2.begin(115200, SERIAL_8N1, 16, 17);
    Console0.println("[INVERTER] Sofar UART2 RX16 TX17 115200 8N1");
#endif

    // Start deferred bring-up (waits for WiFi + auth, then fetches inventory
    // and configures the driver with the real Modbus address)
    xTaskCreatePinnedToCore(
        inverterStartupTask,
        "inverterStartup",
        8192,
        NULL,
        2,
        NULL,
        ARDUINO_RUNNING_CORE
    );
}
