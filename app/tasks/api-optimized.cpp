#include "common.h"
#include "tasks/api-optimized.h"
#include "tasks/cloud-ota.h"
#include "tasks/https-lock.h"
#include <string.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include "config/debug_level.h"
#include "classes/operating-methods.h"
#include <cmath>

#include "tasks/sofarcomm.h"   // batteryCloudDataQueue, APIUpdateQueue externs

#if NTP_TIME_SYNC_ENABLED == true
#include "tasks/fetch-time-from-ntp.h"
#endif

// Forward declarations for API status tracking (display module)
struct APIStatus;
void updateAPIStatus(bool isRequest, bool isSuccess, String operation, String error);

// ---------------------------------------------------------------------------
// API optimization constants
// ---------------------------------------------------------------------------
#define API_CONNECTION_TIMEOUT_MS 12000        // 12 seconds timeout
#define API_RESPONSE_CACHE_TTL_MS 900000       // 15 minutes cache TTL
#define API_MAX_RETRIES 5
#define API_GETNEXTQUARTER_MAX_RETRIES 3       // Fewer retries for quarter-hour to avoid hammering server on 5xx
#define API_INITIAL_BACKOFF_MS 1000            // 1 second initial backoff
#define API_MAX_BACKOFF_MS 30000               // 30 seconds max backoff
#define API_SERVER_ERROR_BACKOFF_MULTIPLIER 2  // 2x backoff for 5xx (reduces server load)
#define API_BACKOFF_JITTER_PERCENT 20          // ±20% jitter
#define API_UPDATE_SOC_THRESHOLD 1.0           // 1% SOC change threshold
#define API_UPDATE_MIN_INTERVAL_MS 60000       // Minimum 1 minute between updates
#define QUARTER_HOUR_MS 900000                 // 15 minutes in milliseconds
#define API_MIN_QUERY_INTERVAL_MS 60000        // Minimum 1 minute between quarter-hour queries
#define API_LOAD_CHANGE_THRESHOLD_W 500        // Significant load change threshold (500W)
#define API_LOAD_CHANGE_PERCENT 20             // Significant load change percentage (20%)

// API Debugging constants
#define API_DEBUG_ENABLED true                 // Enable API debugging
#define API_DEBUG_VERBOSE false                // Enable verbose details (headers, full bodies)
#define API_DEBUG_REQUEST_BODY false           // Log request bodies (only if verbose)
#define API_DEBUG_RESPONSE_BODY false          // Log response bodies (only if verbose)
#define API_DEBUG_INVERTER_DATA false          // Log detailed inverter data mapping

// ---------------------------------------------------------------------------
// File-scope state (was 'static' in a header — single copy now)
// ---------------------------------------------------------------------------
static Preferences preferences;
static const char* NVS_NAMESPACE = "ems_api";

static CachedResponse cachedQuarterHourResponse = {0, "", false, -1};
static unsigned long lastUpdateSent = 0;
static int lastUpdateSOC = -1;
static unsigned long lastQuarterHourQuery = 0;  // Timestamp of last quarter-hour query
static float lastGridPower = 0.0;                // Last grid power for change detection

/**
 * Debug helper: Log inverter data mapping (compact)
 */
void logInverterDataMapping() {
    #if API_DEBUG_INVERTER_DATA == true
        Console0.printf("%d [API] Inverter: SOC=%d%% Bat=%.0fW Grid=%.0fW Solar=%.0fW\n", 
                        millis(), inverterData.battery_soc, inverterData.battery_power, 
                        inverterData.grid_power, inverterData.solarpv1_pwr + inverterData.solarpv2_pwr);
    #endif
}

/**
 * Debug helper: Log API request details (compact).
 * Request/response bodies only when g_api_debug_level >= 2 (serial 'd'/'v' to cycle).
 */
void logAPIRequest(const char* operation, const String& url, const String& headers, const String& body = "") {
    #if API_DEBUG_ENABLED == true
        if (g_api_debug_level >= 1) {
            Console0.printf("%lu [API] %s\n", (unsigned long)millis(), operation);
        }
        if (g_api_debug_level >= 2 && body.length() > 0) {
            Console0.printf("%lu [API] Request: %s\n", (unsigned long)millis(), body.c_str());
        }
    #endif
}

/**
 * Debug helper: Log API response details (compact).
 * Response body only when g_api_debug_level >= 2.
 */
void logAPIResponse(const char* operation, int httpCode, const String& response, unsigned long duration) {
    #if API_DEBUG_ENABLED == true
        if (g_api_debug_level >= 1) {
            if (httpCode == 200) {
                Console0.printf("%lu [API] %s OK (%lums)\n", (unsigned long)millis(), operation, duration);
            } else {
                Console0.printf("%lu [API] %s ERROR %d (%lums)\n", (unsigned long)millis(), operation, httpCode, duration);
            }
        }
        if (g_api_debug_level >= 2 && response.length() > 0 && response.length() < 512) {
            Console0.printf("%lu [API] Response: %s\n", (unsigned long)millis(), response.c_str());
        }
    #endif
}

/**
 * Debug helper: Log battery cloud data mapping (compact)
 */
void logBatteryCloudDataMapping(const batteryclouddata& data) {
    #if API_DEBUG_INVERTER_DATA == true
        Console0.printf("%d [API] Cloud: SOC %d%%->%d%% BatSet=%.0fW TargetGrid=%.0fW Mode=%d Q%d\n",
                        millis(), data.c_soc, data.d_soc, data.calc_batteryload, 
                        data.target_grid_power_w, data.control_mode, data.quarter_hour_period);
    #endif
}

/**
 * Escape a string for JSON (quotes and backslashes) and wrap in double quotes.
 */
String escapeJsonString(const String& s) {
    String r = "\"";
    for (unsigned int i = 0; i < s.length(); i++) {
        char c = s[i];
        if (c == '"')  r += "\\\"";
        else if (c == '\\') r += "\\\\";
        else r += c;
    }
    r += "\"";
    return r;
}

/**
 * Build firmware_build_date (YYYY-MM-DD) from __DATE__ (e.g. "Mar 14 2025").
 */
String getFirmwareBuildDate() {
    const char* months[] = {"Jan","Feb","Mar","Apr","May","Jun","Jul","Aug","Sep","Oct","Nov","Dec"};
    char mon[4] = { __DATE__[0], __DATE__[1], __DATE__[2], '\0' };
    int month = 1;
    for (int i = 0; i < 12; i++) {
        if (strcmp(mon, months[i]) == 0) { month = i + 1; break; }
    }
    char day[3] = { __DATE__[4] == ' ' ? '0' : __DATE__[4], __DATE__[5], '\0' };
    char year[5] = { __DATE__[7], __DATE__[8], __DATE__[9], __DATE__[10], '\0' };
    String d = String(year) + "-" + String(month < 10 ? "0" : "") + String(month) + "-" + String(day);
    return d;
}

/**
 * Modbus connection status from last inverter data timestamp (2 min threshold).
 */
const char* getModbusConnectionStatus() {
    const unsigned long MODBUS_STALE_MS = 120000;
    if (inverterData.timestamp == 0) return "unknown";
    if (millis() - inverterData.timestamp < MODBUS_STALE_MS) return "connected";
    return "disconnected";
}

/**
 * Append controller device info JSON fragment (leading comma included).
 * Caller appends this before the closing "}" of the request body.
 */
void addControllerDeviceInfo(JsonDocument &doc) {
    doc["uptime_seconds"] = (unsigned long)(millis() / 1000);
    doc["firmware_build"] = String(__DATE__) + " " + String(__TIME__);
    doc["firmware_build_date"] = getFirmwareBuildDate();
    doc["modbus_connection_status"] = String(getModbusConnectionStatus());
    doc["wifi_ssid"] = WiFi.SSID();
    doc["wifi_signal"] = WiFi.RSSI();
    doc["wifi_ip"] = WiFi.localIP().toString();
}

// Grid import and battery discharge are positive. Never report stale PV as zero.
static void addHouseholdLoad(JsonDocument &doc) {
    doc["household_load_source"] = "unavailable";
    const auto inv = inverterData;
    const auto meter = meterdata_obj;
    const uint32_t now = millis();
    const auto fresh = [now](uint32_t t) {
        return t != 0 && uint32_t(now - t) < INVERTER_CONTROL_STALE_MS;
    };
    if (!fresh(inv.battery_power_timestamp) || !fresh(inv.pv1_power_timestamp) ||
        !fresh(inv.pv2_power_timestamp)) return;
    const GridMeasure grid = resolveControlGridW(now, meter.lastvalue, meter.pt,
        meter.pa, meter.pb, meter.pc, METER_STALE_MS, inv.grid_power_timestamp,
        inv.grid_power, INVERTER_CONTROL_STALE_MS);
    if (grid.source == GridMeasureSource::None) return;
    const float watts = grid.gridW + inv.battery_power + inv.solarpv1_pwr + inv.solarpv2_pwr;
    if (!std::isfinite(watts)) return;
    doc["household_load_w"] = std::round(watts > 0.0f ? watts : 0.0f);
    doc["household_load_source"] = grid.source == GridMeasureSource::Meter ? "meter" : "inverter";
}

/**
 * Load API credentials from NVS (Non-Volatile Storage)
 */
void loadAPICredentials() {
    preferences.begin(NVS_NAMESPACE, true); // Read-only
    
    String storedApiKey = preferences.getString("api_key", "");
    String storedAuthToken = preferences.getString("auth_token", "");
    
    if (storedApiKey.length() > 0) {
        ems_apiconfig.apiKey = storedApiKey;
        Console0.printf("%d [API] Loaded API key from NVS (%d chars)\n", millis(), storedApiKey.length());
    } else {
        Console0.printf("%d [API] No API key found in NVS\n", millis());
    }
    
    if (storedAuthToken.length() > 0) {
        ems_apiconfig.authToken = storedAuthToken;
        Console0.printf("%d [API] Loaded auth token from NVS (%d chars)\n", millis(), storedAuthToken.length());
    } else {
        Console0.printf("%d [API] No auth token found in NVS\n", millis());
    }
    
    preferences.end();
}

/**
 * Save API credentials to NVS
 */
void saveAPICredentials() {
    preferences.begin(NVS_NAMESPACE, false); // Read-write
    
    if (ems_apiconfig.apiKey.length() > 0) {
        preferences.putString("api_key", ems_apiconfig.apiKey);
    }
    
    if (ems_apiconfig.authToken.length() > 0) {
        preferences.putString("auth_token", ems_apiconfig.authToken);
    }
    
    preferences.end();
}

// Revoke selection without refreshing its lease or overwriting safety bounds.
// Only the API task writes the command mailbox.
static void revokeOperatingMethod() {
    batteryCloudData.control_mode = static_cast<int>(OperatingMethod::SelfConsumption);
    batteryCloudData.target_grid_power_w = 0.0f;
    if (batteryCloudDataQueue != NULL) xQueueOverwrite(batteryCloudDataQueue, &batteryCloudData);
}

/**
 * Clear auth token (used on 401 errors)
 */
void clearAuthToken() {
    revokeOperatingMethod();
    ems_apiconfig.authToken = "";
    preferences.begin(NVS_NAMESPACE, false);
    preferences.remove("auth_token");
    preferences.end();
    Console0.printf("%d [API] Auth token cleared due to 401 error\n", millis());
}

/**
 * Calculate exponential backoff delay with jitter
 * @param retryCount current retry attempt (0 = first retry)
 * @param forServerError if true, use 2x multiplier for 5xx to reduce server load
 */
unsigned long calculateBackoffDelay(int retryCount, bool forServerError = false) {
    // Exponential backoff: 1s, 2s, 4s, 8s, 16s, max 30s (or 2x for server errors)
    unsigned long baseDelay = API_INITIAL_BACKOFF_MS;
    unsigned long maxDelay = API_MAX_BACKOFF_MS;
    if (forServerError) {
        baseDelay *= API_SERVER_ERROR_BACKOFF_MULTIPLIER;
        maxDelay = (API_MAX_BACKOFF_MS * API_SERVER_ERROR_BACKOFF_MULTIPLIER) > 60000 ? 60000 : (API_MAX_BACKOFF_MS * API_SERVER_ERROR_BACKOFF_MULTIPLIER);
    }
    for (int i = 0; i < retryCount && baseDelay < maxDelay; i++) {
        baseDelay *= 2;
    }
    
    if (baseDelay > maxDelay) {
        baseDelay = maxDelay;
    }
    
    // Add jitter: ±20% random variation
    float jitterMultiplier = 1.0 + (random(-API_BACKOFF_JITTER_PERCENT, API_BACKOFF_JITTER_PERCENT) / 100.0);
    unsigned long delay = (unsigned long)(baseDelay * jitterMultiplier);
    
    return delay;
}

/**
 * Read ControlState.quarter_hour_period under mutex (0 if unavailable).
 * Control task is the sole writer; batteryCloudData.quarter_hour_period is not updated.
 */
static int readControlQuarterHourPeriod() {
    int qhp = 0;
    if (controlStateMutex != NULL &&
        xSemaphoreTake(controlStateMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        qhp = controlState.quarter_hour_period;
        xSemaphoreGive(controlStateMutex);
    }
    return qhp;
}

/**
 * Check if cached response is still valid
 */
bool isCachedResponseValid(CachedResponse* cache) {
    if (!cache->valid) {
        return false;
    }
    const int currentQhp = readControlQuarterHourPeriod();
    if (cache->quarterHourPeriod != currentQhp) {
        Console0.printf("%d [API] Quarter-hour changed (cached Q%d, current Q%d), refreshing API response\n",
                        millis(), cache->quarterHourPeriod, currentQhp);
        return false;
    }
    
    unsigned long age = millis() - cache->timestamp;
    return age < API_RESPONSE_CACHE_TTL_MS;
}

/**
 * Configure HTTP client with optimal settings
 */
void configureHTTPClient(HTTPClient* http, const String& url) {
    http->begin(url);
    http->setTimeout(API_CONNECTION_TIMEOUT_MS);
    http->setConnectTimeout(API_CONNECTION_TIMEOUT_MS);
    http->setReuse(false);
}

/**
 * Authenticate with retry logic and exponential backoff
 */
bool auth() {
    if (WiFi.status() != WL_CONNECTED) {
        Console0.printf("%d [API] Auth failed: WiFi not connected\n", millis());
        updateAPIStatus(false, false, "AUTH", "WiFi Disconnected");
        return false;
    }
    
    // If we already have a token, assume it's valid
    if (ems_apiconfig.authToken.length() > 0) {
        Console0.printf("%d [API] Auth token already present (%d chars), skipping auth\n", millis(), ems_apiconfig.authToken.length());
        return true;
    }
    
    // Need to authenticate
    Console0.printf("%d [API] Authenticating...\n", millis());
    updateAPIStatus(true, false, "AUTH", "");
    ems_apiconfig.pending = 1;
    
    bool success = false;
    int retryCount = 0;
    
    while (retryCount < API_MAX_RETRIES && !success) {
        if (retryCount > 0) {
            unsigned long backoffDelay = calculateBackoffDelay(retryCount - 1);
            Console0.printf("%d [API] AUTH retry %d/%d (%lums)\n", millis(), retryCount, API_MAX_RETRIES, backoffDelay);
            vTaskDelay(backoffDelay / portTICK_PERIOD_MS);
        }
        
        String authUrl = ems_apiconfig.baseurl + "auth";
        String headers = "X-APIKEY: " + String(ems_apiconfig.apiKey.substring(0, min(8, (int)ems_apiconfig.apiKey.length()))) + "...";
        logAPIRequest("AUTH", authUrl, headers);
        
        unsigned long requestStart = millis();
        HttpsLock https;
        HTTPClient http;
        configureHTTPClient(&http, authUrl);
        http.addHeader("X-APIKEY", ems_apiconfig.apiKey);
        
        // Request sent (logged by logAPIRequest if enabled)
        int httpCode = http.GET();
        unsigned long requestDuration = millis() - requestStart;
        String payload = http.getString();
        
        logAPIResponse("AUTH", httpCode, payload, requestDuration);
        
        if (httpCode == 200) {
            JsonDocument doc;
            DeserializationError error = deserializeJson(doc, payload);
            
            if (error) {
                updateAPIStatus(false, false, "AUTH", "JSON Parse Error");
                Console0.printf("%d [API] JSON parse error: %s\n", millis(), error.c_str());
                retryCount++;
                http.end();
                continue;
            }
            
            if (doc["AUTHENTICATED"] == "TRUE") {
                ems_apiconfig.authToken = doc["X-AUTHTOKEN"].as<String>();
                saveAPICredentials(); // Persist token to NVS
                updateAPIStatus(false, true, "AUTH", "");
                Console0.printf("%d [API] AUTH OK (token saved)\n", millis());
                success = true;
            } else {
                updateAPIStatus(false, false, "AUTH", "Not Authenticated");
                Console0.printf("%d [API] AUTH FAILED (invalid response)\n", millis());
                http.end();
                break; // Don't retry on authentication failure
            }
        } else if (httpCode == 401) {
            // Invalid API key, don't retry
            updateAPIStatus(false, false, "AUTH", "HTTP 401");
            Console0.printf("%d [API] AUTH FAILED (401 - invalid API key)\n", millis());
            http.end();
            break;
        } else if (httpCode >= 500 || httpCode == 503) {
            // Server error, retry with backoff
            updateAPIStatus(false, false, "AUTH", "HTTP " + String(httpCode));
            Console0.printf("%d [API] Server error %d (retry %d/%d)\n", millis(), httpCode, retryCount + 1, API_MAX_RETRIES);
            retryCount++;
        } else {
            // Other error, don't retry
            updateAPIStatus(false, false, "AUTH", "HTTP " + String(httpCode));
            Console0.printf("%d [API] AUTH ERROR %d\n", millis(), httpCode);
            http.end();
            break;
        }
        
        http.end();
    }
    
    if (!success && retryCount >= API_MAX_RETRIES) {
        Console0.printf("%d [API] ✗ Authentication failed after %d retries\n", millis(), API_MAX_RETRIES);
    }
    
    ems_apiconfig.pending = 0;
    return success;
}

/**
 * Device adoption with retry logic
 */
bool adopt() {
    if (WiFi.status() != WL_CONNECTED) {
        Console0.printf("%d [API] Adoption failed: WiFi not connected\n", millis());
        updateAPIStatus(false, false, "ADOPT", "WiFi Disconnected");
        return false;
    }
    
    Console0.printf("%d [API] Starting device adoption (MAC: %s, PIN: %s)\n", millis(), WiFi.macAddress().c_str(), ems_apiconfig.pincode.c_str());
    updateAPIStatus(true, false, "ADOPT", "");
    ems_apiconfig.pending = 1;
    
    bool success = false;
    int retryCount = 0;
    
    while (retryCount < API_MAX_RETRIES && !success) {
        if (retryCount > 0) {
            unsigned long backoffDelay = calculateBackoffDelay(retryCount - 1);
            Console0.printf("%d [API] Adopt retry %d/%d after %lu ms\n", millis(), retryCount, API_MAX_RETRIES, backoffDelay);
            vTaskDelay(backoffDelay / portTICK_PERIOD_MS);
        }
        
        String adoptUrl = ems_apiconfig.baseurl + "adopt";
        String headers = "X-APIAUTHPIN: " + ems_apiconfig.pincode + ", X-MAC: " + WiFi.macAddress();
        logAPIRequest("ADOPT", adoptUrl, headers);
        
        unsigned long requestStart = millis();
        HttpsLock https;
        HTTPClient http;
        configureHTTPClient(&http, adoptUrl);
        http.addHeader("Content-Type", "application/json");
        http.addHeader("X-APIAUTHPIN", ems_apiconfig.pincode);
        http.addHeader("X-MAC", WiFi.macAddress());
        
        Console0.printf("%d [API] Sending GET request to %s\n", millis(), adoptUrl.c_str());
        int httpCode = http.GET();
        unsigned long requestDuration = millis() - requestStart;
        String response = http.getString();
        
        logAPIResponse("ADOPT", httpCode, response, requestDuration);
        
        if (httpCode == 200) {
            JsonDocument doc;
            DeserializationError error = deserializeJson(doc, response);
            
            if (error) {
                updateAPIStatus(false, false, "ADOPT", "JSON Parse Error");
                retryCount++;
                http.end();
                continue;
            }
            
            if (doc.containsKey("X-APIKEY")) {
                ems_apiconfig.apiKey = doc["X-APIKEY"].as<String>();
                saveAPICredentials(); // Persist API key to NVS
                updateAPIStatus(false, true, "ADOPT", "");
                Console0.printf("%d [API] ✓ Adoption successful (API key: %d chars, saved to NVS)\n", millis(), ems_apiconfig.apiKey.length());
                success = true;
            } else {
                updateAPIStatus(false, false, "ADOPT", "No API Key");
                Console0.printf("%d [API] ✗ Adoption failed: No X-APIKEY in response\n", millis());
                http.end();
                break; // Don't retry on invalid response
            }
        } else if (httpCode == 400 || httpCode == 401) {
            // Bad request or unauthorized, don't retry
            updateAPIStatus(false, false, "ADOPT", "HTTP " + String(httpCode));
            http.end();
            break;
        } else if (httpCode >= 500 || httpCode == 503) {
            // Server error, retry with backoff
            updateAPIStatus(false, false, "ADOPT", "HTTP " + String(httpCode));
            retryCount++;
        } else {
            updateAPIStatus(false, false, "ADOPT", "HTTP " + String(httpCode));
            http.end();
            break;
        }
        
        http.end();
    }
    
    ems_apiconfig.pending = 0;
    return success;
}

/**
 * Get next quarter hour with retry logic.
 *
 * Do not serve this endpoint from the local success cache: the request body now
 * contains live grid, battery and PV telemetry, so a cached response can keep
 * sending an obsolete 0W setpoint while the backend has already recalculated.
 * The cache below is kept only as an offline fallback when the API request fails.
 */
String getnextQuarterHour() {
    // Load the latest quarter-hour period before deciding whether the local cache is still valid.
    if (uxQueueMessagesWaiting(batteryCloudDataQueue) > 0) {
        xQueuePeek(batteryCloudDataQueue, &batteryCloudData, (TickType_t) 10);
    }
    
    // Log inverter data mapping (if verbose)
    logInverterDataMapping();
    
    // Log current battery cloud data (if verbose)
    logBatteryCloudDataMapping(batteryCloudData);
    updateAPIStatus(true, false, "GETNEXTQUARTER", "");
    ems_apiconfig.pending = 1;
    
    if (WiFi.status() != WL_CONNECTED) {
        updateAPIStatus(false, false, "GETNEXTQUARTER", "WiFi Disconnected");
        revokeOperatingMethod();
        ems_apiconfig.pending = 0;
        return "";
    }
    
    String response = "";
    bool success = false;
    int retryCount = 0;
    bool needsReauth = false;
    
    while (retryCount < API_GETNEXTQUARTER_MAX_RETRIES && !success) {
        if (retryCount > 0 && !needsReauth) {
            unsigned long backoffDelay = calculateBackoffDelay(retryCount - 1, true);  // Longer backoff for 5xx
            Console0.printf("%d [API] GETNEXT retry %d (%lums)\n", millis(), retryCount, backoffDelay);
            vTaskDelay(backoffDelay / portTICK_PERIOD_MS);
        }
        
        // Re-authenticate if needed
        if (needsReauth || ems_apiconfig.authToken.length() == 0) {
            needsReauth = false;
            if (!auth()) {
                Console0.printf("%d [API] Re-authentication failed\n", millis());
                break;
            }
        }
        
        String qhUrl = ems_apiconfig.baseurl + "getNextQuarterHour";
        String headers = "X-AUTHTOKEN: " + String(ems_apiconfig.authToken.substring(0, min(12, (int)ems_apiconfig.authToken.length()))) + "...";
        logAPIRequest("GETNEXTQUARTER", qhUrl, headers);
        
        unsigned long requestStart = millis();
        HttpsLock https;
        HTTPClient http;
        configureHTTPClient(&http, qhUrl);
        http.addHeader("Content-Type", "application/json");
        http.addHeader("X-AUTHTOKEN", ems_apiconfig.authToken);
        
        // Prepare JSON body
        String jsonBody = "";
        int socToSend = 0;
        float energyUsage = 0.0f;
        int quarterHourPeriod = 0;
        {
            // Derived values come from ControlState (control task is sole writer)
            ControlState cs;
            if (controlStateMutex != NULL && xSemaphoreTake(controlStateMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
                cs = controlState;
                xSemaphoreGive(controlStateMutex);
                socToSend = cs.i_soc;
                energyUsage = cs.c_energyusagemutation;
                quarterHourPeriod = cs.quarter_hour_period;
            }
        }
        
        if (socToSend == 0) {
            socToSend = (inverterData.battery_soc > 0) ? inverterData.battery_soc : 30;
            #if API_DEBUG_ENABLED == true
                Console0.printf("%d [API] Using inverter SOC: %d%%\n", millis(), socToSend);
            #endif
        }
        
        // EnergyUsage = signed power in kW (positive = importing, negative = exporting)
        if (energyUsage == 0.0) {
            if (meterdata_obj.lastvalue > 0 && (millis() - meterdata_obj.lastvalue) < METER_STALE_MS) {
                // Prefer the 3-phase meter total when fresh
                energyUsage = meterdata_obj.pt / 1000.0;
            } else {
                // Use grid_power as base (convert W to kW)
                // grid_power: positive = importing from grid, negative = exporting to grid
                energyUsage = inverterData.grid_power / 1000.0; // Convert W to kW
            }
            #if API_DEBUG_ENABLED == true
                Console0.printf("%d [API] Calculated EnergyUsage from grid_power: %.3f kW (grid=%.0fW)\n", 
                                millis(), energyUsage, inverterData.grid_power);
            #endif
        }
        
        // Always include SOC, EnergyUsage, live inverter telemetry, QuarterHourPeriod, and controller device info.
        // The backend uses these live values for the current-quarter storage decision (PV surplus vs export).
        // Integer percents/state are decimal JSON numbers (schema note 2026-12-12: was accidental base-2).
        {
            JsonDocument doc;
            doc["SOC"] = socToSend;
            doc["EnergyUsage"] = serialized(String(energyUsage, 3));
            doc["grid_power"] = serialized(String(inverterData.grid_power, 2));
            doc["battery_power"] = serialized(String(inverterData.battery_power, 2));
            doc["solarpv1_pwr"] = serialized(String(inverterData.solarpv1_pwr, 2));
            doc["solarpv2_pwr"] = serialized(String(inverterData.solarpv2_pwr, 2));
            doc["battery_soc"] = inverterData.battery_soc;
            doc["QuarterHourPeriod"] = quarterHourPeriod;
            // Per-phase grid telemetry (DTSU666) when fresh - lets the backend
            // see the true 3-phase grid state. Omitted otherwise.
            if (meterdata_obj.lastvalue > 0 && (millis() - meterdata_obj.lastvalue) < METER_STALE_MS) {
                doc["grid_l1_w"] = serialized(String(meterdata_obj.pa, 1));
                doc["grid_l2_w"] = serialized(String(meterdata_obj.pb, 1));
                doc["grid_l3_w"] = serialized(String(meterdata_obj.pc, 1));
                doc["grid_total_w"] = serialized(String(meterdata_obj.pt, 1));
            }
            addHouseholdLoad(doc);
            addControllerDeviceInfo(doc);
            serializeJson(doc, jsonBody);
        }
        
        #if API_DEBUG_ENABLED == true
            Console0.printf("%d [API] Request body: SOC=%d%%, EnergyUsage=%.3f kW, Grid=%.0fW, Bat=%.0fW, Solar=%.0fW\n",
                            millis(), socToSend, energyUsage, inverterData.grid_power,
                            inverterData.battery_power, inverterData.solarpv1_pwr + inverterData.solarpv2_pwr);
        #endif
        
        int httpCode = http.POST(jsonBody);
        unsigned long requestDuration = millis() - requestStart;
        response = http.getString();
        
        logAPIResponse("GETNEXTQUARTER", httpCode, response, requestDuration);
        if (httpCode != 200) revokeOperatingMethod();
        
        if (httpCode == 200) {
            JsonDocument doc;
            DeserializationError error = deserializeJson(doc, response);
            
            if (error) {
                updateAPIStatus(false, false, "GETNEXTQUARTER", "JSON Parse Error");
                revokeOperatingMethod();
                Console0.printf("%d [API] JSON parse error: %s\n", millis(), error.c_str());
                retryCount++;
                http.end();
                continue;
            }
            
            if (doc["gridload"].is<float>() && std::isfinite(doc["gridload"].as<float>())) {
                batteryCloudData.timestamp = millis();
                batteryCloudData.calc_gridload = doc["gridload"].as<float>();
                batteryCloudData.calc_localload = doc["localload"].as<float>();
                batteryCloudData.calc_batteryload = doc["batteryload"].as<float>();
                batteryCloudData.calc_solarload = doc["solarload"].as<float>();
                batteryCloudData.d_soc = doc["soc"].as<int>();
                batteryCloudData.cur_tariff = doc["tariff"].as<float>();
                batteryCloudData.battery_capacity = doc["batterycap"].as<float>();
                // Keep SOC bounds valid even when optional fields are malformed.
                const auto limits = resolveSocLimits(
                    doc["min_soc"].is<float>() ? doc["min_soc"].as<float>() : 30.0f,
                    doc["max_soc"].is<float>() ? doc["max_soc"].as<float>() : 95.0f);
                batteryCloudData.min_soc = limits.lower;
                batteryCloudData.max_soc = limits.upper;
                // Reuse the established control_mode contract. A batteryload or
                // legacy gridload alone is NOT explicit permission to export.
                batteryCloudData.control_mode = static_cast<int>(OperatingMethod::SelfConsumption);
                batteryCloudData.target_grid_power_w = 0.0f;
                if (doc["control_mode"] == "grid_target" && doc["target_grid_power_w"].is<float>() &&
                    std::isfinite(doc["target_grid_power_w"].as<float>())) {
                    batteryCloudData.control_mode = static_cast<int>(OperatingMethod::GridTarget);
                    batteryCloudData.target_grid_power_w = doc["target_grid_power_w"].as<float>();
                }
                
                xQueueOverwrite(batteryCloudDataQueue, &batteryCloudData);
                
                // Cache the successful response
                cachedQuarterHourResponse.timestamp = millis();
                cachedQuarterHourResponse.data = response;
                cachedQuarterHourResponse.valid = true;
                cachedQuarterHourResponse.quarterHourPeriod = quarterHourPeriod;
                
                updateAPIStatus(false, true, "GETNEXTQUARTER", "");
                
                // Compact summary of received data
                Console0.printf("%d [API] Setpoint: Bat=%.0fW Grid=%.0fW SOC=%d%%->%d%% Tariff=%.3f€\n", 
                                millis(), batteryCloudData.calc_batteryload, batteryCloudData.calc_gridload,
                                batteryCloudData.c_soc, batteryCloudData.d_soc, batteryCloudData.cur_tariff);
                
                success = true;
            } else {
                updateAPIStatus(false, false, "GETNEXTQUARTER", "No Grid Data");
                revokeOperatingMethod();
                Console0.printf("%d [API] Invalid response structure\n", millis());
                retryCount++;
            }
        } else if (httpCode == 401) {
            // Token expired, clear and re-authenticate
            Console0.printf("%d [API] Token expired (401), re-authenticating\n", millis());
            clearAuthToken();
            needsReauth = true;
            retryCount = 0; // Reset retry count for re-auth
        } else if (httpCode == 400) {
            // Bad request, don't retry
            updateAPIStatus(false, false, "GETNEXTQUARTER", "HTTP 400");
            Console0.printf("%d [API] Bad request (400)\n", millis());
            http.end();
            break;
        } else if (httpCode >= 500 || httpCode == 503) {
            // Server error, retry with longer backoff (fewer retries to avoid hammering server)
            updateAPIStatus(false, false, "GETNEXTQUARTER", "HTTP " + String(httpCode));
            Console0.printf("%d [API] Server error %d, will retry (%d/%d)\n", millis(), httpCode, retryCount + 1, API_GETNEXTQUARTER_MAX_RETRIES);
            retryCount++;
        } else {
            updateAPIStatus(false, false, "GETNEXTQUARTER", "HTTP " + String(httpCode));
            Console0.printf("%d [API] HTTP error %d\n", millis(), httpCode);
            retryCount++;
        }
        
        http.end();
    }
    
    ems_apiconfig.pending = 0;
    if (!success) revokeOperatingMethod();
    
    if (!success && cachedQuarterHourResponse.valid) {
        // Diagnostic return only: never republish cache or renew export permission.
        Console0.printf("%d [API] Using stale cached response due to API failure\n", millis());
        return cachedQuarterHourResponse.data;
    }
    
    return response;
}

/**
 * Update device status with SOC change detection
 */
void update(int SOC) {
    // Initialize baseurl if not set (for cases where update() is called from other translation units)
    if (ems_apiconfig.baseurl.length() == 0) {
        ems_apiconfig.baseurl = "https://ems.ef-it.nl/api/";
        Console0.printf("%d [API] Initialized baseurl in update()\n", millis());
    }
    
    // Check if SOC changed significantly (≥1%) or minimum interval passed
    unsigned long now = millis();
    int socChange = (lastUpdateSOC >= 0) ? abs(SOC - lastUpdateSOC) : 999;
    unsigned long timeSinceLastUpdate = (lastUpdateSent > 0) ? (now - lastUpdateSent) : 999999;
    bool shouldUpdate = false;
    
    Console0.printf("%d [API] Update check: SOC=%d%%, LastSOC=%d%%, Change=%d%%, Threshold=%.1f%%, TimeSinceLast=%lu ms\n", 
                    millis(), SOC, lastUpdateSOC, socChange, API_UPDATE_SOC_THRESHOLD, timeSinceLastUpdate);
    
    if (socChange >= API_UPDATE_SOC_THRESHOLD) {
        shouldUpdate = true;
        Console0.printf("%d [API] ✓ SOC changed %.1f%% (>= %.1f%% threshold), triggering update\n", 
                        millis(), (float)socChange, API_UPDATE_SOC_THRESHOLD);
    } else if (timeSinceLastUpdate >= API_UPDATE_MIN_INTERVAL_MS) {
        shouldUpdate = true;
        Console0.printf("%d [API] ✓ Minimum interval passed (%lu ms >= %lu ms), sending update\n", 
                        millis(), timeSinceLastUpdate, API_UPDATE_MIN_INTERVAL_MS);
    } else {
        Console0.printf("%d [API] ✗ Skipping update: SOC change %.1f%% < threshold %.1f%% and interval %lu ms < %lu ms\n", 
                        millis(), (float)socChange, API_UPDATE_SOC_THRESHOLD, timeSinceLastUpdate, API_UPDATE_MIN_INTERVAL_MS);
    }
    
    if (!shouldUpdate) {
        return; // Skip update
    }
    
    if (WiFi.status() != WL_CONNECTED) {
        Console0.printf("%d [API] Update failed: WiFi not connected\n", millis());
        updateAPIStatus(false, false, "UPDATE", "WiFi Disconnected");
        return;
    }
    
    // Check if API key and auth token are available
    if (ems_apiconfig.apiKey.length() == 0 || ems_apiconfig.authToken.length() == 0) {
        Console0.printf("%d [API] Update failed: API key or auth token not available\n", millis());
        updateAPIStatus(false, false, "UPDATE", "No Credentials");
        return;
    }
    
    #if API_DEBUG_ENABLED == true
        Console0.printf("%d [API] UPDATE SOC=%d%%\n", millis(), SOC);
    #endif
    
    updateAPIStatus(true, false, "UPDATE", "");
    ems_apiconfig.pending = 1;
    
    bool success = false;
    int retryCount = 0;
    bool needsReauth = false;
    
    while (retryCount < API_MAX_RETRIES && !success) {
        // Re-authenticate if needed
        if (needsReauth || ems_apiconfig.authToken.length() == 0) {
            needsReauth = false;
            Console0.printf("%d [API] Re-authenticating for update request\n", millis());
            if (!auth()) {
                Console0.printf("%d [API] Re-authentication failed for update\n", millis());
                break;
            }
        }
        
        if (retryCount > 0 && !needsReauth) {
            unsigned long backoffDelay = calculateBackoffDelay(retryCount - 1);
            Console0.printf("%d [API] UPDATE retry %d/%d (%lums)\n", millis(), retryCount, API_MAX_RETRIES, backoffDelay);
            vTaskDelay(backoffDelay / portTICK_PERIOD_MS);
        }
        
        // Ensure baseurl is properly formatted
        String baseUrl = ems_apiconfig.baseurl;
        if (baseUrl.length() == 0) {
            baseUrl = "https://ems.ef-it.nl/api/";
        }
        // Ensure baseurl ends with /
        if (!baseUrl.endsWith("/")) {
            baseUrl += "/";
        }
        String updateUrl = baseUrl + "update";
        
        Console0.printf("%d [API] Update URL: %s\n", millis(), updateUrl.c_str());
        
        String headers = "ap-key: " + String(ems_apiconfig.apiKey.substring(0, min(8, (int)ems_apiconfig.apiKey.length()))) + "...";
        
        String jsonBody;
        // Create JSON body with all inverter and battery stats data (ArduinoJson;
        // field names, conditional inclusion and status strings match the old
        // String-concatenation body exactly).
        // Battery_id and inverter_id are automatically resolved from controller_id by the backend
        {
            // Integer percents/state are decimal JSON numbers (schema note 2026-12-12:
            // previously String(uint16, 2) accidentally serialized base-2 digits).
            JsonDocument doc;
            doc["SOC"] = SOC;
            addCloudMonitor(doc);
            doc["operational_state"] = inverterData.operational_state;
            doc["grid_voltage"] = serialized(String(inverterData.grid_voltage, 2));
            doc["grid_current"] = serialized(String(inverterData.grid_current, 2));
            doc["grid_freq"] = serialized(String(inverterData.grid_freq, 2));
            doc["grid_power"] = serialized(String(inverterData.grid_power, 2));
            doc["battery_power"] = serialized(String(inverterData.battery_power, 2));
            doc["battery_voltage"] = serialized(String(inverterData.battery_voltage, 2));
            doc["battery_current"] = serialized(String(inverterData.battery_current, 2));
            doc["battery_soc"] = inverterData.battery_soc;
            doc["battery_soh"] = inverterData.battery_soh;
            doc["battery_temp"] = serialized(String(inverterData.battery_temp, 2));
            doc["battery_cycles"] = inverterData.battery_cycles;
            doc["solarpv1_pwr"] = serialized(String(inverterData.solarpv1_pwr, 2));
            doc["solarpv2_pwr"] = serialized(String(inverterData.solarpv2_pwr, 2));

            // Energy totals (Wh -> kWh), included only when non-zero (as before)
            if (inverterData.battery_charged > 0)
                doc["battery_charged"] = serialized(String(inverterData.battery_charged / 1000.0, 3));
            if (inverterData.battery_decharged > 0)
                doc["battery_decharged"] = serialized(String(inverterData.battery_decharged / 1000.0, 3));
            if (inverterData.energy_selling_total > 0)
                doc["energy_selling_total"] = serialized(String(inverterData.energy_selling_total / 1000.0, 2));
            if (inverterData.energy_purchase_total > 0)
                doc["energy_purchase_total"] = serialized(String(inverterData.energy_purchase_total / 1000.0, 2));
            if (inverterData.load_today > 0)
                doc["load_today"] = serialized(String(inverterData.load_today / 1000.0, 2));
            if (inverterData.solar_produced > 0)
                doc["solar_produced"] = serialized(String(inverterData.solar_produced / 1000.0, 2));

            // Legacy battery fields (backward compatibility, same conditions as before)
            if (inverterData.battery_voltage > 0)
                doc["voltage"] = serialized(String(inverterData.battery_voltage, 2));
            if (inverterData.battery_current != 0)
                doc["current"] = serialized(String(inverterData.battery_current, 2));
            if (inverterData.battery_power != 0)
                doc["power"] = serialized(String(inverterData.battery_power, 2));
            if (inverterData.battery_temp != 0)
                doc["temperature"] = serialized(String(inverterData.battery_temp, 2));
            if (inverterData.battery_cycles > 0)
                doc["cycles"] = inverterData.battery_cycles;
            if (inverterData.battery_soh > 0)
                doc["health"] = inverterData.battery_soh;
            if (inverterData.battery_charged > 0)
                doc["energy_stored"] = serialized(String(inverterData.battery_charged / 1000.0, 3));

            // Battery status from power direction
            if (inverterData.battery_power > 0) doc["status"] = "discharging";
            else if (inverterData.battery_power < 0) doc["status"] = "charging";
            else doc["status"] = "idle";

            doc["recorded_at"] = millis() / 1000;
            // Per-phase grid telemetry (DTSU666) when fresh
            if (meterdata_obj.lastvalue > 0 && (millis() - meterdata_obj.lastvalue) < METER_STALE_MS) {
                doc["grid_l1_w"] = serialized(String(meterdata_obj.pa, 1));
                doc["grid_l2_w"] = serialized(String(meterdata_obj.pb, 1));
                doc["grid_l3_w"] = serialized(String(meterdata_obj.pc, 1));
                doc["grid_total_w"] = serialized(String(meterdata_obj.pt, 1));
            }
            addHouseholdLoad(doc);
            addControllerDeviceInfo(doc);
            serializeJson(doc, jsonBody);
        }
        
        // Only pass body to logger when debug level >= 2 (never log full JSON in normal mode)
        logAPIRequest("UPDATE", updateUrl, headers, (g_api_debug_level >= 2) ? jsonBody : "");
        
        unsigned long requestStart = millis();
        HttpsLock https;
        HTTPClient http;
        configureHTTPClient(&http, updateUrl);
        http.addHeader("Content-Type", "application/json");
        http.addHeader("ap-key", ems_apiconfig.apiKey);
        // Use X-AUTHTOKEN header (standard format, more likely to be preserved by Apache)
        http.addHeader("X-AUTHTOKEN", ems_apiconfig.authToken);
        
        // Request sent (logged by logAPIRequest if enabled)
        int httpCode = http.POST(jsonBody);
        unsigned long requestDuration = millis() - requestStart;
        String response = http.getString();
        
        logAPIResponse("UPDATE", httpCode, response, requestDuration);
        
        if (httpCode == 200) {
            updateAPIStatus(false, true, "UPDATE", "");
            JsonDocument reply;
            if (!deserializeJson(reply, response) && reply["firmware_pending"].is<bool>() &&
                reply["firmware_pending"].as<bool>()) {
                http.end();
                requestCloudUpdate(ems_apiconfig.apiKey, ems_apiconfig.authToken);
            }
            lastUpdateSent = now;
            lastUpdateSOC = SOC;
            success = true;
            // Update successful (logged by logAPIResponse)
        } else if (httpCode == 401) {
            // Token expired, clear it and re-authenticate
            Console0.printf("%d [API] Token expired (401), re-authenticating for update\n", millis());
            clearAuthToken();
            needsReauth = true;
            retryCount = 0; // Reset retry count for re-auth
            updateAPIStatus(false, false, "UPDATE", "HTTP 401");
            http.end();
            continue; // Continue to retry with new auth token
        } else if (httpCode == 400) {
            // Bad request, don't retry
            updateAPIStatus(false, false, "UPDATE", "HTTP 400");
            http.end();
            break;
        } else if (httpCode >= 500 || httpCode == 503) {
            // Server error, retry
            updateAPIStatus(false, false, "UPDATE", "HTTP " + String(httpCode));
            retryCount++;
        } else {
            updateAPIStatus(false, false, "UPDATE", "HTTP " + String(httpCode));
            retryCount++;
        }
        
        http.end();
    }
    
    ems_apiconfig.pending = 0;
}

/**
 * Calculate milliseconds until next quarter-hour boundary (:00, :15, :30, :45)
 * Requires NTP time to be synchronized
 * Returns minimum of calculated delay or 1 minute
 */
unsigned long getMillisecondsToNextQuarterHour() {
    #if NTP_TIME_SYNC_ENABLED == true
        time_t epochTime = timeClient.getEpochTime();
        
        // Check if NTP time is valid (not 0 or very old)
        if (epochTime < 1000000000) { // Before year 2001, likely invalid
            Console0.printf("%d [API] Invalid NTP time, using 1 minute fallback\n", millis());
            return API_MIN_QUERY_INTERVAL_MS;
        }
        
        // Get current minute and second
        struct tm *timeinfo = gmtime(&epochTime);
        if (timeinfo == nullptr) {
            Console0.printf("%d [API] Failed to get time info, using 1 minute fallback\n", millis());
            return API_MIN_QUERY_INTERVAL_MS;
        }
        
        int currentMinute = timeinfo->tm_min;
        int currentSecond = timeinfo->tm_sec;
        
        // Calculate next quarter-hour boundary
        int nextQuarterMinute = ((currentMinute / 15) + 1) * 15;
        if (nextQuarterMinute >= 60) {
            nextQuarterMinute = 0; // Next hour
        }
        
        // Calculate seconds until next boundary
        int secondsUntilBoundary = (nextQuarterMinute - currentMinute) * 60 - currentSecond;
        if (secondsUntilBoundary <= 0) {
            secondsUntilBoundary = 15 * 60; // Next quarter hour
        }
        
        // Subtract a few seconds for network latency and processing time
        secondsUntilBoundary -= 5;
        if (secondsUntilBoundary < 0) {
            secondsUntilBoundary = 0;
        }
        
        unsigned long delayMs = secondsUntilBoundary * 1000; // Convert to milliseconds
        
        // Enforce minimum interval of 1 minute
        if (delayMs > API_MIN_QUERY_INTERVAL_MS) {
            return delayMs;
        } else {
            return API_MIN_QUERY_INTERVAL_MS;
        }
    #else
        // Fallback: use 1 minute interval if NTP not available
        return API_MIN_QUERY_INTERVAL_MS;
    #endif
}

/**
 * Check if significant load change occurred
 * Returns true if grid power changed by more than threshold
 */
bool hasSignificantLoadChange() {
    // Skip check if lastGridPower hasn't been initialized yet
    if (lastGridPower == 0.0 && inverterData.grid_power == 0.0) {
        return false; // Both are zero, no change
    }
    
    float currentGridPower = inverterData.grid_power;
    
    // First check: absolute change threshold (500W)
    float absoluteChange = abs(currentGridPower - lastGridPower);
    if (absoluteChange >= API_LOAD_CHANGE_THRESHOLD_W) {
        #if API_DEBUG_ENABLED == true
            Console0.printf("%d [API] Significant load change detected: %.0fW -> %.0fW (abs: %.0fW)\n", 
                            millis(), lastGridPower, currentGridPower, absoluteChange);
        #endif
        return true;
    }
    
    // Second check: percentage change threshold (20%)
    if (abs(lastGridPower) > 10.0) { // Only check percentage if last power is significant (>10W)
        float percentChange = (absoluteChange / abs(lastGridPower)) * 100.0;
        if (percentChange >= API_LOAD_CHANGE_PERCENT) {
            #if API_DEBUG_ENABLED == true
                Console0.printf("%d [API] Significant load change detected: %.0fW -> %.0fW (%.1f%%)\n", 
                                millis(), lastGridPower, currentGridPower, percentChange);
            #endif
            return true;
        }
    }
    
    return false;
}

/**
 * Optimized API handler with quarter-hour timing
 */
// Drain the APIUpdateQueue (SOC-triggered update requests from the control
// task). Single-slot queue: one receive, then send the update.
static void processQueuedUpdates(const char* context) {
    if (APIUpdateQueue == NULL) return;
    int queuedSOC = -1;
    if (xQueueReceive(APIUpdateQueue, &queuedSOC, (TickType_t)0) == pdPASS) {
        if (queuedSOC >= 0 && queuedSOC <= 100) {
            Console0.printf("%d [API] Queued update (%s): SOC=%d%%\n", millis(), context, queuedSOC);
            update(queuedSOC);
        }
    }
}

void APIhandler(void * parameter) {
    Console0.printf("%d [API] ===========================================\n", millis());
    Console0.printf("%d [API] Optimized API Handler Started\n", millis());
    Console0.printf("%d [API] API Base URL: %s\n", millis(), ems_apiconfig.baseurl.c_str());
    Console0.printf("%d [API] ===========================================\n", millis());
    
    // Load persisted credentials
    loadAPICredentials();
    
    // Wait for WiFi connection
    Console0.printf("%d [API] Waiting for WiFi connection...\n", millis());
    while (WiFi.status() != WL_CONNECTED) {
        vTaskDelay(5000 / portTICK_PERIOD_MS);
    }
    Console0.printf("%d [API] ✓ WiFi connected\n", millis());
    

    unsigned long startAttemptTime = millis();
    
    for(;;) {
        processQueuedUpdates("main loop");
        
        if (WiFi.status() == WL_CONNECTED) {
            // Step 1: Adoption (one-time)
            if (ems_apiconfig.apiKey.length() == 0) {
                Console0.printf("%d [API] === Starting Device Adoption ===\n", millis());
                ems_apiconfig.status = 1;
                if (adopt()) {
                    Console0.printf("%d [API] ✓ Device adoption completed, proceeding to authentication\n", millis());
                    // Check queue during short delay
                    for (int i = 0; i < 2; i++) {
                        processQueuedUpdates("api handler");
                        vTaskDelay(1000 / portTICK_PERIOD_MS);
                    }
                } else {
                    Console0.printf("%d [API] ✗ Device adoption failed, retrying in 10s\n", millis());
                    // Check queue during retry wait
                    for (int i = 0; i < 10; i++) {
                        processQueuedUpdates("api handler");
                        vTaskDelay(1000 / portTICK_PERIOD_MS);
                    }
                }
                continue;
            }
            
            // Step 2: Authentication
            if (auth()) {
                ems_apiconfig.status = 3;
                
                // Check if we should query (minimum interval passed or significant load change)
                unsigned long now = millis();
                unsigned long timeSinceLastQuery = (lastQuarterHourQuery > 0) ? (now - lastQuarterHourQuery) : 999999;
                bool shouldQuery = false;
                bool loadChangeTriggered = false;
                
                // Check minimum interval
                if (timeSinceLastQuery >= API_MIN_QUERY_INTERVAL_MS) {
                    shouldQuery = true;
                    Console0.printf("%d [API] Minimum interval passed (%lu ms >= %lu ms), querying\n", 
                                    millis(), timeSinceLastQuery, API_MIN_QUERY_INTERVAL_MS);
                }
                
                // Check for significant load change
                if (hasSignificantLoadChange()) {
                    shouldQuery = true;
                    loadChangeTriggered = true;
                    Console0.printf("%d [API] Significant load change detected, querying immediately\n", millis());
                }
                
                // Step 3: Get quarter-hour optimization data
                if (shouldQuery) {
                    Console0.printf("%d [API] === Getting Quarter-Hour Optimization ===\n", millis());
                    String response = getnextQuarterHour();
                    
                    // Update last query time and grid power (always update, even if query failed)
                    lastQuarterHourQuery = now;
                    if (inverterData.grid_power != 0.0 || lastGridPower == 0.0) {
                        lastGridPower = inverterData.grid_power;
                    }
                    
                    // Calculate delay until next query (minimum 1 minute or next quarter-hour boundary)
                    unsigned long delayMs = getMillisecondsToNextQuarterHour();
                    unsigned long delaySeconds = delayMs / 1000;
                    unsigned long delayMinutes = delaySeconds / 60;
                    unsigned long delaySecondsRemainder = delaySeconds % 60;
                    
                    Console0.printf("%d [API] ✓ Quarter-hour request completed\n", millis());
                    if (loadChangeTriggered) {
                        Console0.printf("%d [API] Load change triggered query, next query in %lu ms (%lu min %lu sec)\n", 
                                        millis(), delayMs, delayMinutes, delaySecondsRemainder);
                    } else {
                        Console0.printf("%d [API] Next request scheduled in %lu ms (%lu min %lu sec)\n", 
                                        millis(), delayMs, delayMinutes, delaySecondsRemainder);
                    }
                } else {
                    // Not time to query yet, calculate time until next query
                    unsigned long timeUntilNextQuery = API_MIN_QUERY_INTERVAL_MS - timeSinceLastQuery;
                    if (timeUntilNextQuery > API_MIN_QUERY_INTERVAL_MS || timeUntilNextQuery < 0) {
                        timeUntilNextQuery = API_MIN_QUERY_INTERVAL_MS;
                    }
                    #if API_DEBUG_ENABLED == true
                        Console0.printf("%d [API] Waiting %lu ms until next query (last query: %lu ms ago)\n", 
                                        millis(), timeUntilNextQuery, timeSinceLastQuery);
                    #endif
                }
                
                // Calculate delay (use calculated delay if we just queried, or wait until next query time)
                unsigned long delayMs;
                if (shouldQuery) {
                    delayMs = getMillisecondsToNextQuarterHour();
                    // Ensure minimum delay of 1 minute
                    if (delayMs < API_MIN_QUERY_INTERVAL_MS) {
                        delayMs = API_MIN_QUERY_INTERVAL_MS;
                    }
                } else {
                    delayMs = API_MIN_QUERY_INTERVAL_MS - timeSinceLastQuery;
                    if (delayMs > API_MIN_QUERY_INTERVAL_MS || delayMs < 0) {
                        delayMs = API_MIN_QUERY_INTERVAL_MS;
                    }
                }
                
                // Wait in smaller chunks to allow queue processing and load change detection
                unsigned long chunkDelay = 1000; // 1 second chunks
                unsigned long remainingDelay = delayMs;
                while (remainingDelay > 0) {
                    // Check for update requests from queue during wait
                    processQueuedUpdates("api handler");
                    
                    // Check for load changes during wait (every 5 seconds)
                    if (remainingDelay > 5000 && hasSignificantLoadChange()) {
                        Console0.printf("%d [API] Load change detected during wait, breaking to query immediately\n", millis());
                        break; // Break out of wait loop to query immediately
                    }
                    
                    unsigned long delayToUse = (remainingDelay > chunkDelay) ? chunkDelay : remainingDelay;
                    vTaskDelay(delayToUse / portTICK_PERIOD_MS);
                    remainingDelay -= delayToUse;
                }
                continue;
            } else {
                Console0.printf("%d [API] ✗ Authentication failed, retrying in 5s\n", millis());
                // Check queue during retry wait
                for (int i = 0; i < 5; i++) {
                    processQueuedUpdates("api handler");
                    vTaskDelay(1000 / portTICK_PERIOD_MS);
                }
            }
        } else {
            revokeOperatingMethod();
            Console0.printf("%d [API] ⚠ WiFi disconnected, waiting for reconnection...\n", millis());
            // Check queue during WiFi wait
            for (int i = 0; i < 5; i++) {
                processQueuedUpdates("api handler");
                vTaskDelay(1000 / portTICK_PERIOD_MS);
            }
        }
    }
}

/**
 * Setup API configuration
 */
void setupAPIConfig() {
    ems_apiconfig.baseurl = "https://ems.ef-it.nl/api/"; // Production URL
    // For local testing, use: ems_apiconfig.baseurl = "http://localhost/api/";
    ems_apiconfig.pincode = EMS_ADOPT_PIN;  // from config-secrets.h
    
    // Initialize NVS for credential persistence
    preferences.begin(NVS_NAMESPACE, false);
    
    // Create API handler task
    xTaskCreatePinnedToCore(
        APIhandler,
        "API",           // Task name
        16000,           // Stack size (increased for optimization code)
        NULL,            // Parameter
        1,               // Task priority
        NULL,            // Task handle
        ARDUINO_RUNNING_CORE
    );
    
    Console0.printf("%d [API] Optimized API handler task created\n", millis());
}

