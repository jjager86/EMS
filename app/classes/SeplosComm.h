#ifndef SEPLOS_COMM_H_
#define SEPLOS_COMM_H_

#include <Arduino.h>
#include <SoftwareSerial.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include "config/enums.h"

// Seplos BMS Protocol Constants
#define SEPLOS_START_BYTE 0x7E
#define SEPLOS_END_BYTE 0x68
#define SEPLOS_MAX_CELLS 16
#define SEPLOS_MAX_TEMPS 4
#define SEPLOS_READ_INTERVAL_MS 5000  // Read every 5 seconds
#define SEPLOS_TIMEOUT_MS 2000        // 2 second timeout for responses

// Seplos Command Codes
#define SEPLOS_CMD_READ_BASIC_INFO 0x42  // Read basic information
#define SEPLOS_CMD_READ_CELL_VOLTAGES 0x43  // Read cell voltages
#define SEPLOS_CMD_READ_TEMPERATURES 0x44   // Read temperatures
#define SEPLOS_CMD_READ_SOC 0x45            // Read SOC and status

// BMS Data Structure
struct SeplosBMSData {
    uint8_t address;              // BMS RS485 address
    bool connected;               // Connection status
    unsigned long lastUpdate;      // Last successful update timestamp
    
    // Basic Info
    float totalVoltage;           // Total battery voltage (V)
    float current;                // Current (A, positive=charge, negative=discharge)
    uint16_t soc;                 // State of Charge (0-100%)
    uint16_t soh;                 // State of Health (0-100%)
    uint16_t cycles;              // Cycle count
    
    // Cell Data
    uint8_t cellCount;            // Number of cells
    float cellVoltages[SEPLOS_MAX_CELLS];  // Individual cell voltages (V)
    float cellVoltageMin;         // Minimum cell voltage
    float cellVoltageMax;         // Maximum cell voltage
    float cellVoltageAvg;         // Average cell voltage
    
    // Temperature Data
    uint8_t tempCount;            // Number of temperature sensors
    float temperatures[SEPLOS_MAX_TEMPS];  // Temperatures (°C)
    float tempMin;                // Minimum temperature
    float tempMax;                // Maximum temperature
    float tempAvg;                // Average temperature
    
    // Status Flags
    bool charging;                // Currently charging
    bool discharging;             // Currently discharging
    bool protection;              // Protection active
    uint16_t protectionFlags;     // Protection flags
    
    // Capacity
    float capacityRemaining;      // Remaining capacity (Ah)
    float capacityTotal;          // Total capacity (Ah)
    
    // Timestamp
    unsigned long timestamp;      // Data timestamp
};

class SeplosComm {
public:
    SeplosComm();
    void configure(EspSoftwareSerial::UART &serial, uint8_t bmsAddress, String bmsName, bool &serialClaimed);
    void start(int core);
    void AttachConsole(HardwareSerial &console);
    bool readBasicInfo(SeplosBMSData &data);
    bool readCellVoltages(SeplosBMSData &data);
    bool readTemperatures(SeplosBMSData &data);
    bool readAllData(SeplosBMSData &data);
    SeplosBMSData getLastData();
    
private:
    EspSoftwareSerial::UART *_Serial;
    bool *_SerialClaimed;
    HardwareSerial *Console;
    uint8_t _bmsAddress;
    String _bmsName;
    SeplosBMSData _lastData;

    // Protocol functions
    uint16_t calculateChecksum(uint8_t *data, uint8_t len);
    bool sendCommand(uint8_t cmd, uint8_t *response, uint8_t &responseLen, uint16_t timeout = SEPLOS_TIMEOUT_MS);
    bool parseBasicInfo(uint8_t *data, uint8_t len, SeplosBMSData &bmsData);
    bool parseCellVoltages(uint8_t *data, uint8_t len, SeplosBMSData &bmsData);
    bool parseTemperatures(uint8_t *data, uint8_t len, SeplosBMSData &bmsData);
    
    // Task functions
    static void monitorBMSCallback(void *pvParameters);
    void monitorBMS();
};

#endif // SEPLOS_COMM_H_

