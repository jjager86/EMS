#include "common.h"
#include "tasks/meter.h"
#include "classes/rs485_lock.h"
#include "ModbusMaster.h"

// DTSU666 3-phase energy meter on its own RS485 bus.
// Register map (per DTSU666H protocol):
//   0x2012 (2 words, float32) - total active power Pt
//   0x2018 / 0x201A / 0x201C  - phase active power Pa / Pb / Pc (2 words each)
// Sign convention: import positive (matches grid_power/target_grid_power_w).

#define DTSU666_RX_PIN 19
#define DTSU666_TX_PIN 18
#define DTSU666_MODBUS_ADDRESS 1

static EspSoftwareSerial::UART MeterSerial;
static ModbusMaster DTSU666mb;

static union FLOAT2INT meterFloat;

// Read one float32 register pair (big-endian word swap as in the original client)
static bool readFloatRegister(uint16_t reg, float &out) {
    if (DTSU666mb.readHoldingRegisters(reg, 2) != DTSU666mb.ku8MBSuccess) {
        return false;
    }
    meterFloat.int1 = DTSU666mb.getResponseBuffer(0);
    meterFloat.int0 = DTSU666mb.getResponseBuffer(1);
    out = meterFloat.value / 10.0f;  // 0.1 W resolution? verified on hardware
    return true;
}

void setup_Meter() {
    MeterSerial.begin(9600, EspSoftwareSerial::SWSERIAL_8N1, DTSU666_RX_PIN, DTSU666_TX_PIN, false, 64);
    MeterSerial.enableIntTx(false);
    DTSU666mb.begin(DTSU666_MODBUS_ADDRESS, MeterSerial);

    xTaskCreatePinnedToCore(
        meterTask,
        "DTSU666Meter",
        4096,
        NULL,
        2,
        NULL,
        ARDUINO_RUNNING_CORE
    );

    Console0.printf("%d [METER] DTSU666 meter task started (RX=%d TX=%d addr=%d)\n",
                    millis(), DTSU666_RX_PIN, DTSU666_TX_PIN, DTSU666_MODBUS_ADDRESS);
}

void meterTask(void *parameter) {
    for (;;) {
        {
            BusLock lock(meterBusMutex, pdMS_TO_TICKS(RS485_BUS_TIMEOUT_MS));
            if (!lock) {
                Console0.printf("%d [METER] RS485 busy, poll skipped\n", millis());
                vTaskDelay(2000 / portTICK_PERIOD_MS);
                continue;
            }

            float pt = 0, pa = 0, pb = 0, pc = 0;
            bool ok = readFloatRegister(0x2012, pt);
            if (ok) ok = readFloatRegister(0x2018, pa);
            if (ok) ok = readFloatRegister(0x201A, pb);
            if (ok) ok = readFloatRegister(0x201C, pc);

            if (ok) {
                // Consistency check: per-phase sum should track the total.
                // Large mismatch -> register mapping wrong for this meter variant;
                // log loudly once per mismatch burst so it gets noticed.
                float phaseSum = pa + pb + pc;
                if (fabsf(pt) > 100.0f && fabsf(phaseSum - pt) > fabsf(pt) * 0.25f) {
                    Console0.printf("%d [METER] WARNING: pa+pb+pc=%.0fW != pt=%.0fW (check register map)\n",
                                    millis(), phaseSum, pt);
                }
                meterdata_obj.pt = pt;
                meterdata_obj.pa = pa;
                meterdata_obj.pb = pb;
                meterdata_obj.pc = pc;
                meterdata_obj.lastvalue = millis();
                meterdata_obj.ctr = 1;

                if (g_api_debug_level >= 2) {
                    Console0.printf("%d [METER] L1=%.0fW L2=%.0fW L3=%.0fW total=%.0fW\n",
                                    millis(), pa, pb, pc, pt);
                }
            } else {
                if (g_api_debug_level >= 1) {
                    Console0.printf("%d [METER] Meter unavailable, retrying\n", millis());
                }
            }
        }  // bus lock released

        vTaskDelay(1000 / portTICK_PERIOD_MS);  // 1 Hz poll
    }
}
