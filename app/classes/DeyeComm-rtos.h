#ifndef DEYECOMM_H_
#define DEYECOMM_H_

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include "config/enums.h"
#include <SoftwareSerial.h>
#include "ModbusMaster.h"
#include "DeyeComm-def.h"

#include <WiFi.h>
#include <NTPClient.h>

// Deye / Sunsynk inverter driver — telemetry + cloud-API loop.
// NOTE: Modbus load control (setpoint writes) is NOT implemented for Deye;
// setBatteryManagement computes setpoints for the API loop only.
class DeyeComm {
public:
    DeyeComm(void);
    void configure(uint8_t modbusId, String name, int Phase, EspSoftwareSerial::UART &Serial,
                   bool &SerialClaimed, NTPClient &timeClient,
                   inverterdata &inverterData, QueueHandle_t &batteryCloudDataQueue,
                   bool gridPowerInvert);
    void start(int core);
    void AttachConsole(HardwareSerial &console);

private:
    Inverter _I;
    bool *_SerialClaimed;
    ModbusMaster _Modbus;
    EspSoftwareSerial::UART *_Serial;
    HardwareSerial *Console;
    QueueHandle_t *_batteryCloudDataQueue;
    inverterdata *_inverterData;
    NTPClient *_timeClient;
    float loadPowerHourStart;
    int loadPowerHourStartMin;
    int lastPowerToBattery;
    bool _gridPowerInvert;

    void UpdateInvStatus(String status, int conn_status);
    void setFieldValue(const String &mqttname, float val);
    int addStateInfo(String &state, uint16_t reg, float multiplier, const char *Unit, const char *mqttname,
                     ValueType value_type);

    static void setBatteryManagement(void *pvParameters);
    static void sendDataCallback(void *pvParameters);
    static void RunStateCallback(void *pvParameters);
};

#endif
