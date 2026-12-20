#pragma once
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

// Concurrent TLS handshakes can exhaust ESP32 internal RAM. Declare this
// before the client so its SSL buffers are freed before releasing the lock.
class HttpsLock {
    static SemaphoreHandle_t mutex() {
        static StaticSemaphore_t storage;
        static SemaphoreHandle_t handle = xSemaphoreCreateMutexStatic(&storage);
        return handle;
    }
public:
    HttpsLock() { xSemaphoreTake(mutex(), portMAX_DELAY); }
    ~HttpsLock() { xSemaphoreGive(mutex()); }
    HttpsLock(const HttpsLock &) = delete;
    HttpsLock &operator=(const HttpsLock &) = delete;
};
