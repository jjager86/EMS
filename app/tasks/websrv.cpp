#include "common.h"
#include "tasks/websrv.h"
#include "tasks/cloud-ota.h"
#include "tasks/web-pages.h"
#include "classes/settings-store.h"

#include <WebServer.h>          // built-in ESP32 synchronous web server
#include <ESPmDNS.h>
#include <ArduinoOTA.h>
#include <ArduinoJson.h>
#include <Update.h>
#include <esp_ota_ops.h>

#include "globals.h"
#include "config/debug_level.h"
#include "classes/diag-console.h"
#include "classes/operating-methods.h"
#include <cmath>

// Externs from other modules
extern meterdata meterdata_obj;          // globals
extern inverterdata inverterData;         // globals
extern ControlState controlState;         // globals
extern SemaphoreHandle_t controlStateMutex;

static_assert(sizeof(OTA_PASSWORD) > 1, "Set a non-empty OTA_PASSWORD in config-secrets.h");

static WebServer *server = NULL;

// Reusable %-substitution renderer: subs = "%KEY%|value|%KEY%|value|..."
static String renderPage(const char *page, const String &subs) {
    String out = FPSTR(page);
    out.reserve(out.length() + 256);
    int p = 0;
    while (p < (int)subs.length()) {
        int b = subs.indexOf('|', p);
        if (b < 0) break;
        String key = subs.substring(p, b);
        int e = subs.indexOf('|', b + 1);
        if (e < 0) break;
        String val = subs.substring(b + 1, e);
        out.replace(key, val);
        p = e + 1;
    }
    return out;
}

static ControlState copyControlState() {
    ControlState cs = controlState;
    if (controlStateMutex != NULL && xSemaphoreTake(controlStateMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        cs = controlState;
        xSemaphoreGive(controlStateMutex);
    }
    return cs;
}

static const char *gridSourceName(uint8_t src) {
    switch (static_cast<GridMeasureSource>(src)) {
        case GridMeasureSource::Meter: return "meter";
        case GridMeasureSource::Inverter: return "inverter";
        default: return "none";
    }
}

static void fillBuildInfo(JsonObject build) {
    build["fw"] = FIRMWARE_VERSION;
    build["date"] = __DATE__;
    build["time"] = __TIME__;
#if INVERTER_DRIVER_DEYE
    build["inv"] = "deye";
    build["env"] = "espwroom32-deye";
#else
    build["inv"] = "sofar";
    build["env"] = "espwroom32";
#endif
    const esp_app_desc_t *app = esp_ota_get_app_description();
    if (app) {
        build["proj"] = app->project_name;
        build["idf"] = app->idf_ver;
        char sha[17];
        // First 16 hex chars of ELF SHA256 (enough to identify a build).
        for (int i = 0; i < 8; ++i) {
            sprintf(sha + i * 2, "%02x", app->app_elf_sha256[i]);
        }
        sha[16] = '\0';
        build["elf"] = sha;
    }
}

// ---- JSON status (dashboard + light diagnostics) ----
static void handleApiStatus() {
    ControlState cs = copyControlState();
    const Settings &st = settingsStore.get();

    bool meterFresh = (meterdata_obj.lastvalue > 0) &&
                      (millis() - meterdata_obj.lastvalue) < 5000;
    float gsum = meterFresh ? (meterdata_obj.pa + meterdata_obj.pb + meterdata_obj.pc)
                            : inverterData.grid_power;

    bool invOk = inverterData.timestamp > 0 &&
                 (millis() - inverterData.timestamp) < 60000;
    static const char *invStates[] = {"Standby","Check","Grid","EPS","Fault",
                                      "P-Fault","Upgrade","SelfChg","SVG","PID"};
    const char *invst = (inverterData.operational_state <= 9)
                        ? invStates[inverterData.operational_state] : "?";

    JsonDocument doc;
    doc["gsum"] = (long)gsum;
    doc["gtgt"] = st.gridDefaultTargetW;
    doc["bp"] = (long)inverterData.battery_power;
    doc["soc"] = inverterData.battery_soc;
    doc["pv"] = (long)(inverterData.solarpv1_pwr + inverterData.solarpv2_pwr);
    doc["invst"] = invOk ? invst : "offline";
    doc["l1"] = (long)meterdata_obj.pa;
    doc["l2"] = (long)meterdata_obj.pb;
    doc["l3"] = (long)meterdata_obj.pc;
    doc["msrc"] = meterFresh ? "DTSU666" : "inverter (single-phase)";
    doc["wifi"] = (WiFi.status() == WL_CONNECTED) ? WiFi.SSID() : "disconnected";
    doc["rssi"] = WiFi.RSSI();
    doc["heap"] = ESP.getFreeHeap();
    doc["up"] = (long)(millis() / 1000);
    doc["dbg"] = g_api_debug_level;
    doc["method"] = cs.method;
    doc["gsrc"] = gridSourceName(cs.grid_source);
    doc["set"] = cs.last_setpoint;
    doc["reason"] = cs.reason;
    doc["cs"]["iset"] = cs.i_soc;
    doc["cs"]["qhp"] = cs.quarter_hour_period;
    doc["cs"]["usage"] = cs.c_energyusagemutation;
    doc["cs"]["req"] = (long)cs.requested_batteryload;

    String out;
    serializeJson(doc, out);
    server->send(200, "application/json", out);
}

// ---- JSON debug (agent / operator diagnostics) ----
static void handleApiDebug() {
    ControlState cs = copyControlState();
    const Settings &st = settingsStore.get();
    const unsigned long now = millis();

    auto ageMs = [now](unsigned long ts) -> long {
        if (ts == 0) return -1;
        return (long)(now - ts);
    };

    JsonDocument doc;
    fillBuildInfo(doc["build"].to<JsonObject>());
    addCloudMonitor(doc);
    doc["up"] = (long)(now / 1000);
    doc["heap"] = ESP.getFreeHeap();
    doc["wifi"]["ssid"] = (WiFi.status() == WL_CONNECTED) ? WiFi.SSID() : "";
    doc["wifi"]["ip"] = WiFi.localIP().toString();
    doc["wifi"]["rssi"] = WiFi.RSSI();
    doc["wifi"]["ok"] = WiFi.status() == WL_CONNECTED;
    doc["telnet"]["port"] = Console0.telnetPort();
    doc["telnet"]["client"] = Console0.telnetClientConnected();
    doc["dbg"] = g_api_debug_level;

    doc["grid"]["source"] = gridSourceName(cs.grid_source);
    doc["grid"]["w"] = cs.grid_w;
    doc["grid"]["controlW"] = cs.control_w;
    if (isnan(cs.smoothed_grid_w)) doc["grid"]["smoothedW"] = nullptr;
    else doc["grid"]["smoothedW"] = cs.smoothed_grid_w;
    doc["grid"]["targetW"] = cs.target_grid_w;
    doc["grid"]["meterAgeMs"] = ageMs(meterdata_obj.lastvalue);
    doc["grid"]["invAgeMs"] = ageMs(inverterData.grid_power_timestamp);
    doc["grid"]["l1"] = meterdata_obj.pa;
    doc["grid"]["l2"] = meterdata_obj.pb;
    doc["grid"]["l3"] = meterdata_obj.pc;
    doc["grid"]["pt"] = meterdata_obj.pt;

    doc["battery"]["w"] = inverterData.battery_power;
    doc["battery"]["soc"] = inverterData.battery_soc;
    doc["battery"]["powerAgeMs"] = ageMs(inverterData.battery_power_timestamp);
    doc["battery"]["socAgeMs"] = ageMs(inverterData.battery_soc_timestamp);
    doc["battery"]["pv"] = inverterData.solarpv1_pwr + inverterData.solarpv2_pwr;

    doc["control"]["method"] = cs.method;
    doc["control"]["setpoint"] = cs.last_setpoint;
    doc["control"]["rawSetpoint"] = cs.raw_setpoint;
    doc["control"]["requested"] = cs.requested_batteryload;
    doc["control"]["piIntegralW"] = cs.pi_integral_w;
    doc["control"]["telemetryFresh"] = cs.telemetry_fresh;
    doc["control"]["exportAllowed"] = cs.export_allowed;
    doc["control"]["gridCtlEnabled"] = cs.grid_ctl_enabled;
    doc["control"]["reason"] = cs.reason;
    doc["control"]["ageMs"] = ageMs(cs.timestamp);
    doc["control"]["cSoc"] = cs.c_soc;
    doc["control"]["iSoc"] = cs.i_soc;
    doc["control"]["qhp"] = cs.quarter_hour_period;

    doc["cloud"]["mode"] = cs.cloud_control_mode;
    doc["cloud"]["targetW"] = cs.cloud_target_w;
    doc["cloud"]["fresh"] = cs.cloud_target_fresh;
    doc["cloud"]["receivedAgeMs"] = ageMs(cs.cloud_received_at);
    doc["cloud"]["apiAuth"] = ems_apiconfig.authToken.length() > 0;

    doc["settings"]["en"] = st.gridControlEnabled;
    doc["settings"]["kp"] = st.gridKp;
    doc["settings"]["ki"] = st.gridKi;
    doc["settings"]["al"] = st.gridEmaAlpha;
    doc["settings"]["im"] = st.gridIntegralMaxW;
    doc["settings"]["tg"] = st.gridDefaultTargetW;

    // One line at a time — a full ring copy is ~3KB and blew the telnet stack;
    // keep the web task lean as well (JsonDocument already uses a lot of stack).
    JsonArray log = doc["log"].to<JsonArray>();
    char line[DIAG_LOG_LINE_LEN];
    size_t n = Console0.recentCount();
    // newestIndex 0 = newest; emit oldest→newest for agents.
    for (size_t i = n; i > 0; --i) {
        if (Console0.copyRecentLine(i - 1, line, sizeof(line))) {
            log.add(line);
        }
    }

    String out;
    serializeJson(doc, out);
    server->send(200, "application/json", out);
}

// ---- Pages ----
static String indexSubs() {
    const Settings &st = settingsStore.get();
    bool meterFresh = (meterdata_obj.lastvalue > 0) &&
                      (millis() - meterdata_obj.lastvalue) < 5000;
    long gsum = meterFresh ? (long)(meterdata_obj.pa + meterdata_obj.pb + meterdata_obj.pc)
                           : (long)inverterData.grid_power;
    bool invOk = inverterData.timestamp > 0 &&
                 (millis() - inverterData.timestamp) < 60000;
    String heap = String(ESP.getFreeHeap() / 1024) + " kB";
    unsigned long up = millis() / 1000;
    String ups = (up < 3600) ? String(up / 60) + "m" : String(up / 3600) + "h";

    return String("%IP%|") + WiFi.localIP().toString() +
           "|%GSUM%|" + String(gsum) +
           "|%GTGT%|" + String(st.gridDefaultTargetW) +
           "|%BP%|" + String((long)inverterData.battery_power) +
           "|%SOC%|" + String(inverterData.battery_soc) +
           "|%PV%|" + String((long)(inverterData.solarpv1_pwr + inverterData.solarpv2_pwr)) +
           "|%INVST%|" + (invOk ? "inverter ok" : "inverter offline") +
           "|%L1%|" + String((long)meterdata_obj.pa) +
           "|%L2%|" + String((long)meterdata_obj.pb) +
           "|%L3%|" + String((long)meterdata_obj.pc) +
           "|%MSRC%|" + (meterFresh ? "DTSU666" : "inverter (1-phase)") +
           "|%WIFI%|" + ((WiFi.status() == WL_CONNECTED) ? WiFi.SSID() : "disconnected") +
           "|%RSSI%|" + String(WiFi.RSSI()) + " dBm" +
           "|%HEAP%|" + heap +
           "|%UP%|" + ups +
           "|%INVBUS%|" + (invOk ? "ok" : "no data") +
           "|%BMSBUS%|" + (invOk ? "ok" : "no data") +
           "|%MTRBUS%|" + (meterFresh ? "ok" : "no data") +
           "|%APIAUTH%|" + (ems_apiconfig.authToken.length() > 0 ? "token ok" : "none") +
           "|%APISET%|" + (controlState.timestamp > 0 ? "recent" : "waiting") +
           "|%DBGLVL%|" + String(g_api_debug_level) + " (0/1/2)" +
           "|%FW%|" + FIRMWARE_VERSION + " " + __DATE__ +
           "|%DEV%|" + DEVICE_NAME;
}

static String settingsSubs() {
    const Settings &st = settingsStore.get();
    return String("%ENC%|") + (st.gridControlEnabled ? "checked" : "") +
           "|%KP%|" + String(st.gridKp, 2) +
           "|%KI%|" + String(st.gridKi, 2) +
           "|%AL%|" + String(st.gridEmaAlpha, 2) +
           "|%IM%|" + String(st.gridIntegralMaxW) +
           "|%TG%|" + String(st.gridDefaultTargetW) +
           "|%DBG%|" + String(st.debugLevel);
}

static size_t otaCapacity();

static String updateSubs() {
#if INVERTER_DRIVER_DEYE
    const char *variant = "Deye/Sunsynk";
    const char *environment = "espwroom32-deye";
#else
    const char *variant = "Sofar";
    const char *environment = "espwroom32";
#endif
    return String("%FW%|") + FIRMWARE_VERSION + " " + __DATE__ + " " + __TIME__ +
           "|%DEV%|" + DEVICE_NAME +
           "|%UP%|" + String(millis() / 60000) + "m" +
           "|%VARIANT%|" + variant + "|%ENV%|" + environment +
           "|%CAPACITY%|" + String(otaCapacity()) + "|";
}

// ---- Basic auth (username admin / OTA_PASSWORD from config-secrets.h) ----
static bool checkAuth() {
    if (!server->authenticate("admin", OTA_PASSWORD)) {
        server->requestAuthentication();
        return false;
    }
    return true;
}

// ---- Settings API ----
static void handleSettingsPost() {
    if (!server->hasArg("plain")) {
        server->send(400, "application/json", "{\"ok\":false,\"err\":\"no body\"}");
        return;
    }
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, server->arg("plain"));
    if (err) {
        server->send(400, "application/json", "{\"ok\":false,\"err\":\"bad JSON\"}");
        return;
    }

    if (doc.containsKey("db")) {                      // debug level only
        int lvl = doc["db"].as<int>();
        if (!settingsStore.updateDebugLevel(lvl)) {
            server->send(400, "application/json", "{\"ok\":false,\"err\":\"level must be 0-2\"}");
            return;
        }
        g_api_debug_level = lvl;                      // apply immediately
    } else if (doc.containsKey("kp")) {               // grid params
        bool en = doc["en"] | false;
        float kp = doc["kp"] | NAN;
        float ki = doc["ki"] | NAN;
        float al = doc["al"] | NAN;
        int   im = doc["im"] | -1;
        int   tg = doc["tg"].is<int>() ? doc["tg"].as<int>() : -1;
        if (isnan(kp) || isnan(ki) || isnan(al) || im < 0 || tg < 0) {
            server->send(400, "application/json", "{\"ok\":false,\"err\":\"missing or invalid fields\"}");
            return;
        }
        if (!settingsStore.updateGrid(kp, ki, al, im, tg, en)) {
            server->send(400, "application/json", "{\"ok\":false,\"err\":\"value out of range\"}");
            return;
        }
        // grid controller reads settingsStore live each cycle
    } else {
        server->send(400, "application/json", "{\"ok\":false,\"err\":\"nothing to update\"}");
        return;
    }

    Console0.printf("%d [WEB] Settings updated via web UI\n", millis());
    server->send(200, "application/json", "{\"ok\":true}");
}

static void handleSettingsReset() {
    settingsStore.reset();
    g_api_debug_level = settingsStore.get().debugLevel;
    Console0.printf("%d [WEB] Settings reset to defaults\n", millis());
    server->send(200, "application/json", "{\"ok\":true}");
}

// All upload state is owned exclusively by the web task. ArduinoOTA.handle()
// and handleClient() run serially here: neither can write flash concurrently.
enum class UploadState { Idle, Receiving, Received, Failed };
static UploadState uploadState = UploadState::Idle;
static size_t uploadExpected = 0;
static size_t uploadWritten = 0;
static String uploadError;
static bool rebootPending = false;
static unsigned long rebootScheduledAt = 0;

static size_t otaCapacity() {
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *next = esp_ota_get_next_update_partition(nullptr);
    return running && next && running->address != next->address ? next->size : 0;
}

static void failUpload(const String &message) {
    if (uploadState != UploadState::Failed) uploadError = message;
    uploadState = UploadState::Failed;
    if (Update.isRunning()) Update.abort();
}

static void resetUpload() {
    if (Update.isRunning()) Update.abort();
    uploadState = UploadState::Idle;
    uploadExpected = uploadWritten = 0;
    uploadError = "";
}

static void scheduleReboot() {
    rebootPending = true;
    rebootScheduledAt = millis();
}

// ---- Browser firmware upload handlers ----
// Both callbacks authenticate before touching the updater. A custom size header
// makes browser cross-origin form submissions fail closed (no CORS is enabled),
// and lets Update.end() require the entire declared image, not a partial upload.
static void handleUpdateFinished() {
    if (!checkAuth()) return;
    if (uploadState != UploadState::Received || uploadWritten != uploadExpected) {
        const String message = uploadError.length() ? uploadError :
            "Expected one complete multipart firmware file and X-Firmware-Size header";
        failUpload(message);
        server->send(400, "text/plain", message);
        return;
    }
    if (!Update.end()) {
        const String message = String("Firmware validation failed: ") + Update.errorString();
        failUpload(message);
        Console0.printf("[WEB] OTA failed: %s\n", message.c_str());
        server->send(500, "text/plain", message);
        return;
    }
    if (g_api_debug_level >= 1) {
        Console0.printf("[WEB] OTA image accepted (%u bytes); reboot scheduled\n",
                        (unsigned)uploadWritten);
    }
    server->sendHeader("Connection", "close");
    server->send(200, "text/plain", "Firmware accepted; reboot scheduled. Verify the firmware after reconnecting.");
    scheduleReboot();
}

static void handleUpdateChunk() {
    if (!checkAuth()) {
        // Stop reading an unauthorized body rather than sending a 401 per chunk.
        server->client().stop();
        return;
    }
    HTTPUpload &upload = server->upload();
    if (upload.status == UPLOAD_FILE_START) {
        if (uploadState != UploadState::Idle) {
            failUpload("Send exactly one firmware file");
            return;
        }
        const String sizeHeader = server->header("X-Firmware-Size");
        const size_t capacity = otaCapacity();
        if (!capacity) {
            failUpload("No inactive OTA partition; install the OTA partition layout over USB");
            return;
        }
        if (!sizeHeader.length() || sizeHeader.length() > 7) {
            failUpload("Missing or invalid X-Firmware-Size header");
            return;
        }
        for (unsigned int i = 0; i < sizeHeader.length(); ++i) {
            if (sizeHeader[i] < '0' || sizeHeader[i] > '9') {
                failUpload("Invalid X-Firmware-Size header");
                return;
            }
        }
        uploadExpected = (size_t)sizeHeader.toInt();
        if (!uploadExpected || uploadExpected > capacity ||
            upload.name != "firmware" || !upload.filename.endsWith(".bin")) {
            failUpload("Use one firmware .bin within the OTA slot capacity");
            return;
        }
        if (!Update.begin(uploadExpected, U_FLASH)) {
            failUpload(String("Cannot start update: ") + Update.errorString());
            return;
        }
        uploadState = UploadState::Receiving;
        if (g_api_debug_level >= 1) Console0.printf("[WEB] OTA upload started\n");
    } else if (upload.status == UPLOAD_FILE_WRITE) {
        if (uploadState != UploadState::Receiving) return;
        if (upload.currentSize > uploadExpected - uploadWritten) {
            failUpload("Firmware exceeds declared size");
            return;
        }
        if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
            failUpload(String("Firmware write failed: ") + Update.errorString());
            return;
        }
        uploadWritten += upload.currentSize;
        // Yield to peer tasks. Never suspend inverter control or disable watchdogs.
        vTaskDelay(1);
    } else if (upload.status == UPLOAD_FILE_END) {
        if (uploadState != UploadState::Receiving) return;
        if (uploadWritten != uploadExpected || upload.totalSize != uploadWritten) {
            failUpload("Incomplete firmware upload");
            return;
        }
        uploadState = UploadState::Received; // commit only after the whole request
    } else if (upload.status == UPLOAD_FILE_ABORTED) {
        failUpload("Firmware upload aborted; retry the complete file");
    }
}

// ---- Web server + OTA task: starts once WiFi is up, then serves forever ----
static void webServerTask(void *param) {
    // Wait for WiFi (this module starts from setup() before WiFi connects)
    while (WiFi.status() != WL_CONNECTED) {
        vTaskDelay(500 / portTICK_PERIOD_MS);
    }

    settingsStore.begin();
    g_api_debug_level = settingsStore.get().debugLevel;

    // ArduinoOTA and HTTP share Update, exclusively on this task.
    configTime(0, 0, NTP_SERVER, "pool.ntp.org");
    ArduinoOTA.setHostname(DEVICE_NAME);
    ArduinoOTA.setPassword(OTA_PASSWORD);
    ArduinoOTA.setPort(8266);
    ArduinoOTA.setMdnsEnabled(false); // one mDNS owner, restarted with WiFi
    ArduinoOTA.setRebootOnSuccess(false);
    ArduinoOTA.onStart([]() {
        // Firmware only: do not allow the IDE uploader to overwrite data storage.
        if (ArduinoOTA.getCommand() != U_FLASH || !otaCapacity()) {
            Update.abort();
            Console0.printf("[OTA] Rejected non-firmware update or missing OTA slot\n");
            return;
        }
        if (g_api_debug_level >= 1) Console0.printf("[OTA] Network upload started\n");
    });
    ArduinoOTA.onEnd([]() {
        if (g_api_debug_level >= 1) Console0.printf("[OTA] Firmware accepted; reboot scheduled\n");
        scheduleReboot();
    });
    ArduinoOTA.onError([](ota_error_t error) {
        // Core 2.0.6 does not abort every connection/error path itself.
        if (Update.isRunning()) Update.abort();
        Console0.printf("[OTA] Upload failed (%u); no reboot scheduled\n", (unsigned)error);
    });

    server = new WebServer(80);
    const char *headers[] = {"X-Firmware-Size"};
    server->collectHeaders(headers, 1);

    server->on("/", HTTP_GET, []() {
        if (checkAuth()) server->send(200, "text/html", renderPage(INDEX_HTML, indexSubs()));
    });
    server->on("/api/status", HTTP_GET, []() {
        if (checkAuth()) handleApiStatus();
    });
    server->on("/api/debug", HTTP_GET, []() {
        if (checkAuth()) handleApiDebug();
    });
    server->on("/settings", HTTP_GET, []() {
        if (checkAuth()) server->send(200, "text/html", renderPage(SETTINGS_HTML, settingsSubs()));
    });
    server->on("/api/settings", HTTP_POST, []() {
        if (checkAuth()) handleSettingsPost();
    });
    server->on("/api/settings", HTTP_DELETE, []() {
        if (checkAuth()) handleSettingsReset();
    });
    server->on("/update", HTTP_GET, []() {
        if (checkAuth()) server->send(200, "text/html", renderPage(UPDATE_HTML, updateSubs()));
    });

    // Browser firmware upload (multipart POST)
    server->on("/update", HTTP_POST, handleUpdateFinished, handleUpdateChunk);

    server->onNotFound([]() {
        if (checkAuth()) server->send(404, "text/plain", "not found");
    });

    bool networkReady = false;
    IPAddress boundAddress;
    for (;;) {
        if (rebootPending) {
            // Allow the HTTP/TCP reply to leave, but accept no second update.
            if (millis() - rebootScheduledAt >= 1000) ESP.restart();
            vTaskDelay(1);
            continue;
        }
        const bool connected = WiFi.status() == WL_CONNECTED;
        if (networkReady && (!connected || WiFi.localIP() != boundAddress)) {
            server->stop();
            ArduinoOTA.end();
            MDNS.end();
            resetUpload();
            networkReady = false;
        }
        if (!connected) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        if (!networkReady) {
            boundAddress = WiFi.localIP();
            server->begin();
            ArduinoOTA.begin();
            if (MDNS.begin(DEVICE_NAME)) {
                MDNS.addService("http", "tcp", 80);
                MDNS.enableArduino(8266, true);
            }
            networkReady = true;
            if (g_api_debug_level >= 1) {
                Console0.printf("[WEB] Server started: http://%s (admin; OTA password)\n",
                                boundAddress.toString().c_str());
                Console0.printf("[WEB] http://%s.local; ArduinoOTA port 8266\n", DEVICE_NAME);
            }
        }
        if (serviceCloudUpdate(otaCapacity())) {
            scheduleReboot();
            continue;
        }
        // Leave headroom for incoming packets and HTTP requests during TLS.
        if (ESP.getFreeHeap() < 16384 || ESP.getMaxAllocHeap() < 4096) {
            vTaskDelay(pdMS_TO_TICKS(100));
            continue;
        }
        ArduinoOTA.handle();
        if (!rebootPending) {
            server->handleClient();
            // Multipart parsing is synchronous. Any active upload on return
            // without success was aborted/malformed; never carry it to a request.
            resetUpload();
        }
        vTaskDelay(pdMS_TO_TICKS(10) ? pdMS_TO_TICKS(10) : 1);
    }
}

void setup_WebServer() {
    xTaskCreatePinnedToCore(
        webServerTask,
        "webSrv",
        12288,
        NULL,
        1,       // low priority: UI, never the control loop
        NULL,
        ARDUINO_RUNNING_CORE
    );
}
