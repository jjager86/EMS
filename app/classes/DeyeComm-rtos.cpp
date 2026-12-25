#include "DeyeComm-rtos.h"
#include "../globals.h"
#include "rs485_lock.h"
#include "../config/queueDefinitions.h"
#include "../config/enums.h"
#include "../config/config.h"
#include "operating-methods.h"
#include "settings-store.h"
#include <algorithm>
#include <cmath>
#include <cstring>

extern QueueHandle_t APIUpdateQueue;

// Deye status register map (file-local)
static struct mqtt_status_register deye_mqtt_status_reads[] = {
    { DEYE_REG_RUNSTATE, 1, "", "operational_state", "", UINT16 },
    { DEYE_REG_GRID_V, 10, "V", "grid_voltage", "", UINT16 },
    { DEYE_REG_GRID_I, 100, "A", "grid_current", "", INT16 },
    { DEYE_REG_GRID_HZ, 100, "Hz", "grid_freq", "", UINT16 },
    { DEYE_REG_GRID_P, 1, "W", "grid_power", "", INT16 },
    { DEYE_REG_BATT_P, 1, "W", "battery_power", "", INT16 },
    { DEYE_REG_BATT_V, 100, "V", "battery_voltage", "", UINT16 },
    { DEYE_REG_BATT_I, 100, "A", "battery_current", "", INT16 },
    { DEYE_REG_BATT_SOC, 1, "%", "battery_soc", "", UINT16 },
    { DEYE_REG_BATT_SOH, 1, "%", "battery_soh", "", UINT16 },
    { DEYE_REG_BATT_TEMP, 10, "C", "battery_temp", "", INT16 },
    { DEYE_REG_BATT_CYCLES, 1, "", "battery_cycles", "", UINT16 },
    { DEYE_REG_PV1, 1, "W", "solarpv1_pwr", "", UINT16 },
    { DEYE_REG_PV2, 1, "W", "solarpv2_pwr", "", UINT16 },
};


DeyeComm::DeyeComm()
    : Console(nullptr), loadPowerHourStart(0), loadPowerHourStartMin(0), lastPowerToBattery(0), _gridPowerInvert(false) {}

void DeyeComm::configure(uint8_t modbusId, String name, int Phase, EspSoftwareSerial::UART &Serial, bool &SerialClaimed,
                         NTPClient &timeClient, inverterdata &inverterData,
                         QueueHandle_t &batteryCloudDataQueue, bool gridPowerInvert) {
    _I.modbusId = modbusId;
    _I.name = name;
    _I.Phase = Phase;
    _Modbus.begin(_I.modbusId, Serial);
    _Serial = &Serial;
    _SerialClaimed = &SerialClaimed;
    _timeClient = &timeClient;
    _inverterData = &inverterData;
    _batteryCloudDataQueue = &batteryCloudDataQueue;
    _gridPowerInvert = gridPowerInvert;
}

void DeyeComm::AttachConsole(Print &console) { Console = &console; }

void DeyeComm::setFieldValue(const String &mqttname, float val) {
    if (!Console) return;
    try {
        _inverterData->timestamp = millis();
        if (mqttname == "grid_power" && _gridPowerInvert) {
            val = -val;
        }
        if (mqttname == "operational_state") {
            _inverterData->operational_state = static_cast<uint16_t>(val);
        } else if (mqttname == "grid_voltage") {
            _inverterData->grid_voltage = val;
        } else if (mqttname == "grid_current") {
            _inverterData->grid_current = val;
        } else if (mqttname == "grid_freq") {
            _inverterData->grid_freq = val;
        } else if (mqttname == "grid_power") {
            _inverterData->grid_power = val;
            _inverterData->grid_power_timestamp = millis();
        } else if (mqttname == "battery_power") {
            _inverterData->battery_power = val;
            _inverterData->battery_power_timestamp = millis();
        } else if (mqttname == "battery_voltage") {
            _inverterData->battery_voltage = val;
        } else if (mqttname == "battery_current") {
            _inverterData->battery_current = val;
        } else if (mqttname == "battery_soc") {
            _inverterData->battery_soc = static_cast<uint16_t>(val);
            _inverterData->battery_soc_timestamp = millis();
        } else if (mqttname == "battery_soh") {
            _inverterData->battery_soh = static_cast<uint16_t>(val);
        } else if (mqttname == "battery_temp") {
            _inverterData->battery_temp = val;
        } else if (mqttname == "battery_cycles") {
            _inverterData->battery_cycles = static_cast<uint16_t>(val);
        } else if (mqttname == "solarpv1_pwr") {
            _inverterData->solarpv1_pwr = val;
            _inverterData->pv1_power_timestamp = millis();
        } else if (mqttname == "solarpv2_pwr") {
            _inverterData->solarpv2_pwr = val;
            _inverterData->pv2_power_timestamp = millis();
        } else if (mqttname == "battery_charged") {
            _inverterData->battery_charged = static_cast<uint32_t>(val);
        } else if (mqttname == "battery_decharged") {
            _inverterData->battery_decharged = static_cast<uint32_t>(val);
        } else if (mqttname == "energy_selling_total") {
            _inverterData->energy_selling_total = static_cast<uint32_t>(val);
        } else if (mqttname == "energy_purchase_total") {
            _inverterData->energy_purchase_total = static_cast<uint32_t>(val);
        } else if (mqttname == "load_today") {
            _inverterData->load_today = static_cast<uint32_t>(val);
        } else if (mqttname == "solar_produced") {
            _inverterData->solar_produced = static_cast<uint32_t>(val);
        }
    } catch (...) {
        Console->printf("%lu [DEYE] Error setting field '%s'\n", static_cast<unsigned long>(millis()), mqttname.c_str());
    }
}


void DeyeComm::UpdateInvStatus(String status, int conn_status) {
    _I.status = status;
    _I.conn_status = conn_status;
}

int DeyeComm::addStateInfo(String &state, uint16_t reg, float multiplier, const char *Unit, const char *mqttname,
                           ValueType value_type) {
    float val;
    int len = 1;
    uint8_t result;
    if (value_type == INT32 || value_type == UINT32 || value_type == FLOAT) {
        len = 2;
    }
    result = _Modbus.readHoldingRegisters(reg, len);
    if (result == _Modbus.ku8MBSuccess) {
        if (!(state == "{")) {
            state += ",";
        }
        switch (value_type) {
        case UINT32: {
            uint32_t raw_val = ((uint32_t)_Modbus.getResponseBuffer(0) << 16) | _Modbus.getResponseBuffer(1);
            val = multiplier > 0 ? raw_val / multiplier : raw_val;
            break;
        }
        case INT32: {
            int32_t raw_val = ((int32_t)_Modbus.getResponseBuffer(1) << 16) | _Modbus.getResponseBuffer(0);
            val = multiplier > 0 ? raw_val / multiplier : raw_val;
            break;
        }
        case UINT16: {
            uint16_t raw_val = _Modbus.getResponseBuffer(0);
            val = multiplier > 0 ? raw_val / multiplier : raw_val;
            break;
        }
        case INT16: {
            int16_t raw_val = (int16_t)_Modbus.getResponseBuffer(0);
            val = multiplier > 0 ? raw_val / multiplier : raw_val;
            break;
        }
        case FLOAT: {
            uint32_t raw_val = ((uint32_t)_Modbus.getResponseBuffer(1) << 16) | _Modbus.getResponseBuffer(0);
            val = *((float *)&raw_val);
            break;
        }
        }
        state += "\"" + String(mqttname) + "\":" + String(val);
        setFieldValue(mqttname, val);
    }
    return 0;
}

void DeyeComm::sendDataCallback(void *pvParameters) {
    DeyeComm *_this = (DeyeComm *)pvParameters;
    for (;;) {
        if (_this->_I.conn_status > 0) {
            BusLock lock(sofarBusMutex, pdMS_TO_TICKS(RS485_BUS_TIMEOUT_MS));
            if (!lock) {
                _this->Console->printf("%lu [DEYE_%s] RS485 busy, value scan skipped\n",
                                       static_cast<unsigned long>(millis()), _this->_I.name.c_str());
                vTaskDelay(5000 / portTICK_PERIOD_MS);
                continue;
            }
            String state = "{";
            for (unsigned l = 0; l < sizeof(deye_mqtt_status_reads) / sizeof(struct mqtt_status_register); l++) {
                _this->addStateInfo(state, deye_mqtt_status_reads[l].regnum, deye_mqtt_status_reads[l].multiplier,
                                    deye_mqtt_status_reads[l].unit, deye_mqtt_status_reads[l].mqtt_name,
                                    deye_mqtt_status_reads[l].value_type);
                vTaskDelay(500 / portTICK_PERIOD_MS);
            }
            state += "}";
            _this->_I.jsonbuffer = state;
        }
        vTaskDelay(5000 / portTICK_PERIOD_MS);
    }
}

void DeyeComm::RunStateCallback(void *pvParameters) {
    DeyeComm *_this = (DeyeComm *)pvParameters;
    for (;;) {
        bool sc = *_this->_SerialClaimed;
        {
            BusLock lock(sofarBusMutex, pdMS_TO_TICKS(RS485_BUS_TIMEOUT_MS));
            if (!lock) {
                _this->Console->printf("%lu [DEYE_%s] RS485 busy, runstate poll skipped\n",
                                       static_cast<unsigned long>(millis()), _this->_I.name.c_str());
                vTaskDelay( 5000 / portTICK_PERIOD_MS);
                continue;
            }
            _this->Console->printf("%lu [DEYE_%s] RunState poll addr %d... ", static_cast<unsigned long>(millis()),
                                   _this->_I.name.c_str(), _this->_I.modbusId);
            uint8_t result = _this->_Modbus.readHoldingRegisters(DEYE_REG_RUNSTATE, 1);
            if (result == _this->_Modbus.ku8MBSuccess) {
                _this->_I.conn_status = 1;
                _this->_I.RunningState = _this->_Modbus.getResponseBuffer(0);
                _this->Console->printf("state=%u\n", (unsigned)_this->_I.RunningState);
            } else {
                _this->Console->printf("unavailable, backoff 5s\n");
                vTaskDelay(5000 / portTICK_PERIOD_MS);
                continue;
            }
        } // bus lock released
        vTaskDelay(RUNSTATE_INTERVAL / portTICK_PERIOD_MS);
    }
}

void DeyeComm::setBatteryManagement(void *pvParameters) {
    DeyeComm *_this = (DeyeComm *)pvParameters;
    static unsigned long lastControlNoticeMs = 0;

    for (;;) {
        int fnParam = 0;
        QueueHandle_t queue = *_this->_batteryCloudDataQueue;

        // Local method 0 remains available without NTP/cloud connectivity.
        int currentMinute = _this->_timeClient->isTimeSet() ? _this->_timeClient->getMinutes() : 0;
        int currentQuarter = currentMinute / 15;
        int remainingMinutes = 15 - (currentMinute % 15);

        batteryclouddata data{};
        xQueuePeek(queue, &data, 0);

        data.c_soc = static_cast<float>(_this->_inverterData->battery_soc);
        data.quarter_hour_period = currentQuarter;
        float currentSoC = static_cast<float>(data.c_soc);
        float currentGridPower = static_cast<float>(_this->_inverterData->grid_power);

        if (remainingMinutes == 15) {
            _this->loadPowerHourStart = currentGridPower;
            _this->loadPowerHourStartMin = 15 - remainingMinutes;
            data.i_soc = data.c_soc;
        } else if (_this->loadPowerHourStart == 0) {
            _this->loadPowerHourStart = currentGridPower;
            _this->loadPowerHourStartMin = 15 - remainingMinutes;
        }

        if (data.i_soc == 0) {
            data.i_soc = data.c_soc;
        }

        float calculated_usage = 0;
        if (((15 - remainingMinutes) - _this->loadPowerHourStartMin) >= 2) {
            float elapsedMinutes = (15 - remainingMinutes) - _this->loadPowerHourStartMin;
            float averagePower = (currentGridPower + _this->loadPowerHourStart) / 2.0f;
            calculated_usage = averagePower / 1000.0f;
            data.c_energyusagemutation = calculated_usage;
        } else {
            calculated_usage = currentGridPower / 1000.0f;
            data.c_energyusagemutation = calculated_usage;
        }

        const auto limits = resolveSocLimits(data.min_soc, data.max_soc);
        const float minSOC = limits.lower;
        const float maxSOC = limits.upper;
        const OperatingDecision decision = selectOperatingMethod(data.control_mode,
            data.target_grid_power_w, data.timestamp, millis(), CLOUD_TARGET_STALE_MS,
            settingsStore.get().gridDefaultTargetW);
        const inverterdata &inv = *_this->_inverterData;
        const unsigned long now = millis();
        // Prefer fresh DTSU666; else inverter grid_power. Stale/missing -> None.
        const GridMeasure grid = resolveControlGridW(
            now, meterdata_obj.lastvalue, meterdata_obj.pt,
            meterdata_obj.pa, meterdata_obj.pb, meterdata_obj.pc, METER_STALE_MS,
            inv.grid_power_timestamp, currentGridPower, INVERTER_CONTROL_STALE_MS);
        const float gridW = (grid.source != GridMeasureSource::None) ? grid.gridW : currentGridPower;
        bool telemetryFresh = inv.battery_power_timestamp > 0 &&
            now - inv.battery_power_timestamp < INVERTER_CONTROL_STALE_MS &&
            inv.battery_soc_timestamp > 0 && now - inv.battery_soc_timestamp < INVERTER_CONTROL_STALE_MS &&
            inv.battery_soc <= 100 && grid.source != GridMeasureSource::None;
        float requestedW = limitBatteryExport(gridW + inv.battery_power - decision.targetGridW,
            gridW, inv.battery_power, telemetryFresh, decision.batteryExportAllowed, decision.targetGridW);
        int powerToBattery = static_cast<int>(std::max(float(-MAX_POWER), std::min(float(MAX_POWER), requestedW)));

        if (currentSoC < minSOC) {
            float socDeficit = minSOC - currentSoC;
            int minChargePower = static_cast<int>(-1200 - (socDeficit * 50));
            minChargePower = std::max(minChargePower, -2500);
            if (powerToBattery > minChargePower) {
                powerToBattery = minChargePower;
            }
        } else if ((currentSoC <= minSOC && powerToBattery > 0) ||
                   (currentSoC >= maxSOC && powerToBattery < 0)) {
            powerToBattery = 0;
        }
        if (!telemetryFresh) powerToBattery = 0;

        if (powerToBattery > 0) {
            fnParam = std::min(powerToBattery, MAX_POWER);
        } else if (powerToBattery < 0) {
            fnParam = std::max(powerToBattery, -MAX_POWER);
        } else {
            fnParam = 0;
        }

        data.requested_batteryload = static_cast<float>(fnParam);
        // Publish derived values to ControlState (sole writer: this task)
        if (controlStateMutex != NULL && xSemaphoreTake(controlStateMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            controlState.c_soc = data.c_soc;
            controlState.i_soc = data.i_soc;
            controlState.quarter_hour_period = data.quarter_hour_period;
            controlState.c_energyusagemutation = data.c_energyusagemutation;
            controlState.requested_batteryload = data.requested_batteryload;
            controlState.last_setpoint = fnParam;
            controlState.timestamp = millis();
            controlState.method = static_cast<int>(decision.method);
            controlState.grid_source = static_cast<uint8_t>(grid.source);
            controlState.grid_w = gridW;
            controlState.control_w = (grid.source != GridMeasureSource::None) ? grid.controlW : gridW;
            controlState.target_grid_w = decision.targetGridW;
            controlState.pi_integral_w = 0.0f;
            controlState.smoothed_grid_w = NAN;
            controlState.raw_setpoint = powerToBattery;
            controlState.telemetry_fresh = telemetryFresh;
            controlState.export_allowed = decision.batteryExportAllowed;
            controlState.grid_ctl_enabled = false;
            controlState.cloud_target_fresh = (decision.method == OperatingMethod::GridTarget);
            controlState.cloud_control_mode = data.control_mode;
            controlState.cloud_target_w = data.target_grid_power_w;
            controlState.cloud_received_at = data.timestamp;
            const char *reason = !telemetryFresh ? "telemetry_stale"
                : (fnParam == 0 ? "standby_or_zero" : "deye_telemetry_only");
            strncpy(controlState.reason, reason, sizeof(controlState.reason) - 1);
            controlState.reason[sizeof(controlState.reason) - 1] = '\0';
            xSemaphoreGive(controlStateMutex);
        }

        if (_this->lastPowerToBattery == fnParam) {
            int socToSend = static_cast<int>(currentSoC);
            if (APIUpdateQueue != NULL) {
                xQueueOverwrite(APIUpdateQueue, &socToSend);
            }
            vTaskDelay(1000 / portTICK_PERIOD_MS);
            continue;
        }
        _this->lastPowerToBattery = fnParam;

        int socToSend = static_cast<int>(currentSoC);
        if (APIUpdateQueue != NULL) {
            xQueueOverwrite(APIUpdateQueue, &socToSend);
        }

        unsigned long nowMs = millis();
        if (nowMs - lastControlNoticeMs >= 900000) {
            _this->Console->printf(
                "%lu [DEYE_%s] Modbus load control not implemented for Deye; telemetry + API loop active (setpoint=%dW)\n",
                static_cast<unsigned long>(nowMs), _this->_I.name.c_str(), fnParam);
            lastControlNoticeMs = nowMs;
        }

        vTaskDelay(1000 / portTICK_PERIOD_MS);
    }
}

void DeyeComm::start(int core) {
    xTaskCreatePinnedToCore(RunStateCallback, "DeyeRunState", 2000, (void *)this, 2, NULL, core);
    xTaskCreatePinnedToCore(setBatteryManagement, "DeyeBatteryMgmt", 8192, (void *)this, 2, NULL, core);
    xTaskCreatePinnedToCore(sendDataCallback, "DeyeFetchValues", 3000, (void *)this, 2, NULL, core);
}
