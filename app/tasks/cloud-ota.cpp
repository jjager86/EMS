#include "common.h"
#include "tasks/cloud-ota.h"
#include "tasks/https-lock.h"
#include "classes/operating-methods.h"
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <Update.h>
#include <esp_ota_ops.h>
#include <mbedtls/sha256.h>
#include <atomic>
#include <memory>

// Trust only the configured EMS host and its public CA. Never follow a URL
// supplied in an update response, including redirects.
static const char root[] = R"PEM(-----BEGIN CERTIFICATE-----
MIICGzCCAaGgAwIBAgIQQdKd0XLq7qeAwSxs6S+HUjAKBggqhkjOPQQDAzBPMQsw
CQYDVQQGEwJVUzEpMCcGA1UEChMgSW50ZXJuZXQgU2VjdXJpdHkgUmVzZWFyY2gg
R3JvdXAxFTATBgNVBAMTDElTUkcgUm9vdCBYMjAeFw0yMDA5MDQwMDAwMDBaFw00
MDA5MTcxNjAwMDBaME8xCzAJBgNVBAYTAlVTMSkwJwYDVQQKEyBJbnRlcm5ldCBT
ZWN1cml0eSBSZXNlYXJjaCBHcm91cDEVMBMGA1UEAxMMSVNSRyBSb290IFgyMHYw
EAYHKoZIzj0CAQYFK4EEACIDYgAEzZvVn4CDCuwJSvMWSj5cz3es3mcFDR0HttwW
+1qLFNvicWDEukWVEYmO6gbf9yoWHKS5xcUy4APgHoIYOIvXRdgKam7mAHf7AlF9
ItgKbppbd9/w+kHsOdx1ymgHDB/qo0IwQDAOBgNVHQ8BAf8EBAMCAQYwDwYDVR0T
AQH/BAUwAwEB/zAdBgNVHQ4EFgQUfEKWrt5LSDv6kviejM9ti6lyN5UwCgYIKoZI
zj0EAwMDaAAwZQIwe3lORlCEwkSHRhtFcP9Ymd70/aTSVaYgLXTWNLxBo1BfASdW
tL4ndQavEi51mI38AjEAi/V3bNTIZargCyzuFJ0nN6T5U6VR5CmD1/iQMVtCnwr1
/q4AaOeMSQ+2b1tbFfLn
-----END CERTIFICATE-----
)PEM";
#if INVERTER_DRIVER_DEYE
static const char marker[] = "EMS-OTA:espwroom32-deye";
#else
static const char marker[] = "EMS-OTA:espwroom32";
#endif
static const char *const target = marker + sizeof("EMS-OTA:") - 1;

struct Credentials { String key, token; };
static std::atomic<Credentials*> pending{nullptr};
static std::atomic<const char*> status{"idle"};

static String hexDigest(const uint8_t *bytes) {
    char out[65];
    for (int i = 0; i < 32; ++i) snprintf(out + 2*i, 3, "%02x", bytes[i]);
    return String(out);
}

void addCloudMonitor(JsonDocument &doc) {
    auto m = doc["monitor"].to<JsonObject>();
    m["version"] = FIRMWARE_VERSION;
    m["target"] = target;
    m["elf"] = hexDigest(esp_ota_get_app_description()->app_elf_sha256);
    m["ota"] = status.load();
    m["heap"] = ESP.getFreeHeap();
    m["min_heap"] = ESP.getMinFreeHeap();
    m["reset"] = int(esp_reset_reason());
    m["uptime_s"] = millis()/1000;
    m["rssi"] = WiFi.RSSI();
    ControlState cs{};
    if (!controlStateMutex || xSemaphoreTake(controlStateMutex, pdMS_TO_TICKS(20)) != pdTRUE) return;
    cs = controlState;
    xSemaphoreGive(controlStateMutex);
    m["soc"] = cs.c_soc;
    m["source"] = cs.grid_source == uint8_t(GridMeasureSource::Meter) ? "meter" :
                  cs.grid_source == uint8_t(GridMeasureSource::Inverter) ? "inverter" : "none";
    m["grid_w"] = cs.grid_w;
    m["target_w"] = cs.target_grid_w;
    m["requested_w"] = cs.last_setpoint;
    m["fresh"] = cs.telemetry_fresh;
    m["reason"] = cs.reason;
}

// API task only. An update response is a wake-up hint, never authorization.
void requestCloudUpdate(const String &key, const String &token) {
    static uint32_t last = 0;
    if (pending.load() || (last && uint32_t(millis()-last) < 300000)) return;
    auto job = new(std::nothrow) Credentials{key,token};
    if (!job || !job->key.length() || !job->token.length()) { delete job; return; }
    last = millis();
    status = "queued";
    pending.store(job);
}

static const char *download(const Credentials &job, size_t capacity) {
    if (!capacity || Update.isRunning()) return "slot_unavailable";
    if (time(nullptr) < 1700000000) return "clock_unset";
    HttpsLock https;
    WiFiClientSecure tls;
    tls.setCACert(root);
    HTTPClient http;
    http.setTimeout(8000);
    http.setConnectTimeout(8000);
    http.setReuse(false);
    if (!http.begin(tls, "https://ems.ef-it.nl/api/firmware")) return "init_failed";
    const char *headers[] = {"X-Firmware-SHA256","X-Firmware-Target","X-Firmware-ELF"};
    http.collectHeaders(headers, 3);
    http.addHeader("X-APIKEY",job.key);
    http.addHeader("X-AUTHTOKEN",job.token);
    http.addHeader("X-Firmware-Target",target);
    http.addHeader("X-Firmware-ELF",hexDigest(esp_ota_get_app_description()->app_elf_sha256));
    int code = http.GET();
    if (code == 204) return "idle";
    if (code != 200) return code < 0 ? "connection_failed" : "http_failed";
    const int size = http.getSize();
    const String expected = http.header(headers[0]);
    const String elf = http.header(headers[2]);
    if (size < 208 || size_t(size) > capacity || expected.length() != 64 ||
        http.header(headers[1]) != target || elf.length() != 64) return "invalid_manifest";
    if (elf == hexDigest(esp_ota_get_app_description()->app_elf_sha256)) return "current";
    if (!Update.begin(size, U_FLASH)) return "begin_failed";
    status = "downloading";
    uint8_t buf[1024];
    mbedtls_sha256_context sha;
    mbedtls_sha256_init(&sha);
    bool ok = mbedtls_sha256_starts_ret(&sha,0) == 0;
    uint32_t start = millis();
    int total = 0;
    auto &stream = http.getStream();
    while (ok && total < size && uint32_t(millis()-start) < 120000) {
        size_t count = std::min(sizeof(buf),size_t(size-total));
        size_t used = 0;
        uint32_t progress = millis();
        while (used < count && uint32_t(millis()-start) < 120000 &&
               uint32_t(millis()-progress) < 8000) {
            if (!stream.available()) { delay(5); continue; }
            int n = stream.read(buf+used,count-used);
            if (n <= 0) break;
            used += n;
            progress = millis();
        }
        if (used != count) { ok = false; break; }
        if (!total) {
            // ESP32 image header + first segment header + app descriptor.
            const size_t offset = 32 + offsetof(esp_app_desc_t,app_elf_sha256);
            if (buf[0] != 0xe9 || count < offset+32 || hexDigest(buf+offset) != elf) {
                ok = false;
                break;
            }
        }
        ok = mbedtls_sha256_update_ret(&sha,buf,count) == 0 && Update.write(buf,count) == count;
        total += count;
        delay(1);
    }
    uint8_t hash[32];
    ok = ok && total == size && mbedtls_sha256_finish_ret(&sha,hash) == 0 && hexDigest(hash) == expected;
    mbedtls_sha256_free(&sha);
    if (!ok) { Update.abort(); return "verification_failed"; }
    return Update.end(false) ? "rebooting" : "image_failed";
}

// Only the web task owns Update, including local HTTP and Arduino OTA.
bool serviceCloudUpdate(size_t capacity) {
    std::unique_ptr<Credentials> job(pending.exchange(nullptr));
    if (!job) return false;
    status = "connecting";
    const char *result = download(*job,capacity);
    status = result;
    Console0.printf("[CLOUD OTA] %s\n",result);
    return strcmp(result,"rebooting") == 0;
}
