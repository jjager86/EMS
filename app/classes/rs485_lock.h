#ifndef RS485_LOCK_H
#define RS485_LOCK_H

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

// RAII guard for an RS485 bus mutex. Guarantees release on every early
// return — the old bool-claim pattern released on some paths only.
// Usage:
//     BusLock lock(sofarBusMutex, pdMS_TO_TICKS(5000));
//     if (!lock) { /* skip cycle, bus busy */ }
struct BusLock {
    SemaphoreHandle_t &m;
    bool taken;

    BusLock(SemaphoreHandle_t &mutex, TickType_t timeout)
        : m(mutex), taken(mutex != NULL && xSemaphoreTake(mutex, timeout) == pdTRUE) {}

    ~BusLock() { if (taken) xSemaphoreGive(m); }

    // false when the mutex was not acquired within the timeout
    explicit operator bool() const { return taken; }
};

#endif  // RS485_LOCK_H
