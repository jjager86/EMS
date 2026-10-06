#include "common.h"
#include "tasks/sofarcomm.h"
#include <ArduinoJson.h>
#include <HTTPClient.h>

#include "tasks/fetch-time-from-ntp.h"

// Forward declaration to access global API configuration
extern struct APIconfig ems_apiconfig;  // defined in globals.cpp

#define MAX_INVERTER_COUNT 4

// Single inverter instance (only one serial bus)
#if INVERTER_DRIVER_DEYE
DeyeComm Inverter1;
#else
SofarComm SofarInv1;
#endif
static EspSoftwareSerial::UART SofarSerial;
bool SofarSerialClaimed = false;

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

// Deferred inverter bring-up: setup_SofarComm() previously fetched inventory
// in setup() BEFORE WiFi/auth existed, so the Modbus address always fell back
// to the default (12). This task waits for connectivity (same pattern as
// SeplosBMSTask), then fetches inventory and starts the driver with the real
// address. Inverter polling starts up to ~30s later at boot.
static void inverterStartupTask(void *parameter) {
    while (WiFi.status() != WL_CONNECTED || ems_apiconfig.authToken.length() == 0) {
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
    Inverter1.AttachConsole(Serial);
    Inverter1.start(1);
#else
    Console0.printf("%d [INVERTER] Sofar driver selected (compile-time)\n", millis());
    SofarInv1.configure(modbusAddr, invName.c_str(), 1, SofarSerial, SofarSerialClaimed,
                       timeClient, inverterData, batteryCloudDataQueue);
    SofarInv1.AttachConsole(Serial);
    SofarInv1.start(1);
#endif

    Console0.printf("%d [INVERTER] Setup complete\n", millis());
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
    SofarSerial.begin(115200, EspSoftwareSerial::SWSERIAL_8N1, 16, 17);
    SofarSerial.enableIntTx(false);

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
