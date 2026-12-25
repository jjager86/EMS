#ifndef SOFARCOMM_H_
#define SOFARCOMM_H_

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include "config/enums.h"

#include "ModbusMaster.h"

#include "SofarComm-def.h"
#include <WiFi.h>
#include <NTPClient.h>

class SofarComm {
public:
  SofarComm(void);
  void configure(uint8_t modbusId, String name, int Phase,
                 Stream &bus,
                 NTPClient &timeClient, inverterdata &inverterData,
                 QueueHandle_t &batteryCloudDataQueue);
  void start(int core);
  void AttachConsole(Print &console);
  void setFieldValue(const String& mqttname, float val);

private:
    Inverter _I;
    ModbusMaster _Modbus;
    bool readWords(uint16_t reg, uint16_t count, uint16_t *words);
    Print *Console;
    int lastPowerToBattery;
    unsigned long lastModeChangeMs;
    QueueHandle_t *_batteryCloudDataQueue;
    inverterdata *_inverterData;
    NTPClient *_timeClient;
    float loadPowerHourStart;
    int loadPowerHourStartMin;

    static void setBatteryManagement(void* pvParameters);
    static void sendDataCallback(void* pvParameters);
    static void RunStateCallback(void* pvParameters);
    void UpdateInvStatus(String status, int conn_status);
    unsigned int batteryWatts();
    int addStateInfo(String &state, uint16_t reg, float multiplier, const char* Unit, const char* mqttname, ValueType value_type);
};
#endif
