#include "common.h"
#include "tasks/websrv.h"
#include "tasks/web-pages.h"
#include "classes/settings-store.h"

#include <WebServer.h>          // built-in ESP32 synchronous web server
#include <ESPmDNS.h>
#include <ArduinoOTA.h>
#include <ArduinoJson.h>
#include <Update.h>

#include "globals.h"
#include "config/debug_level.h"

// Externs from other modules
extern meterdata meterdata_obj;          // globals
extern inverterdata inverterData;         // globals
extern ControlState controlState;         // globals
extern SemaphoreHandle_t controlStateMutex;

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

// ---- JSON status ----
static void handleApiStatus() {
    ControlState cs = controlState;
    if (controlStateMutex != NULL && xSemaphoreTake(controlStateMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        cs = controlState;
        xSemaphoreGive(controlStateMutex);
    }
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
    doc["cs"]["iset"] = cs.i_soc;
    doc["cs"]["qhp"] = cs.quarter_hour_period;
    doc["cs"]["usage"] = cs.c_energyusagemutation;
    doc["cs"]["req"] = (long)cs.requested_batteryload;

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

static String updateSubs() {
    return String("%FW%|") + FIRMWARE_VERSION + " " + __DATE__ +
           "|%DEV%|" + DEVICE_NAME +
           "|%UP%|" + String(millis() / 60000) + "m";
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
        int   tg = doc["tg"] | 0;
        if (isnan(kp) || isnan(ki) || isnan(al) || im < 0) {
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

// ---- Browser firmware upload handlers ----
// NOTE: the /update POST route bypasses the per-route lambda pattern (it needs
// the two-callback form), so auth lives HERE: both handlers verify before
// doing anything. Authentication is evaluated per-request from headers, and
// WebServer dispatches the upload callbacks after headers are parsed, so a
// rejected request never reaches Update.write().
static void handleUpdateFinished() {
    if (!checkAuth()) return;   // 401 challenge already sent
    if (Update.end(true)) {
        Console0.printf("%d [WEB] OTA upload done (%u bytes), rebooting\n",
                        millis(), Update.size());
        server->send(200, "text/plain", "OK - rebooting");
        delay(500);
        ESP.restart();
    } else {
        Console0.printf("%d [WEB] OTA upload FAILED: %d\n",
                        millis(), Update.getError());
        server->send(500, "text/plain",
                     String("update error: ") + String(Update.getError()));
    }
}

// Core-2.0.6 WebServer API: the upload callback is void() and the current
// chunk comes from server->upload().
static void handleUpdateChunk() {
    if (!checkAuth()) return;
    HTTPUpload &upload = server->upload();
    if (upload.status == UPLOAD_FILE_START) {
        Console0.printf("[WEB] Upload begin: %s\n", upload.filename.c_str());
        if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
            Update.printError(Console0);
        }
    } else if (upload.status == UPLOAD_FILE_WRITE) {
        if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
            Update.printError(Console0);
        }
    } else if (upload.status == UPLOAD_FILE_END) {
        // finalize in handleUpdateFinished (the POST completion handler)
    } else if (upload.status == UPLOAD_FILE_ABORTED) {
        Update.end(false);
        Console0.printf("[WEB] Upload aborted\n");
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

    // ArduinoOTA (IDE / ota upload, port 8266)
    ArduinoOTA.setHostname(DEVICE_NAME);
    ArduinoOTA.setPassword(OTA_PASSWORD);
    ArduinoOTA.setPort(8266);
    ArduinoOTA.begin();

    // mDNS: http://<DEVICE_NAME>.local
    if (MDNS.begin(DEVICE_NAME)) {
        MDNS.addService("http", "tcp", 80);
    }

    server = new WebServer(80);

    server->on("/", HTTP_GET, []() {
        if (checkAuth()) server->send(200, "text/html", renderPage(INDEX_HTML, indexSubs()));
    });
    server->on("/api/status", HTTP_GET, []() {
        if (checkAuth()) handleApiStatus();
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

    server->onNotFound([]() { server->send(404, "text/plain", "not found"); });
    server->begin();

    Console0.printf("%d [WEB] Server started: http://%s (user 'admin', password from config-secrets.h)\n",
                    millis(), WiFi.localIP().toString().c_str());
    Console0.printf("%d [WEB] Also: http://%s.local · ArduinoOTA port 8266\n",
                    millis(), DEVICE_NAME);

    for (;;) {
        ArduinoOTA.handle();
        server->handleClient();
        vTaskDelay(2 / portTICK_PERIOD_MS);
    }
}

void setup_WebServer() {
    xTaskCreatePinnedToCore(
        webServerTask,
        "webSrv",
        8192,
        NULL,
        1,       // low priority: UI, never the control loop
        NULL,
        ARDUINO_RUNNING_CORE
    );
}
