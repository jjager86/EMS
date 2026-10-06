#include "SeplosComm.h"
#include "config/config.h"

SeplosComm::SeplosComm() {
    _Serial = nullptr;
    _SerialClaimed = nullptr;
    Console = nullptr;
    _bmsAddress = 0;
    _bmsName = "";
    memset(&_lastData, 0, sizeof(SeplosBMSData));
}

void SeplosComm::configure(EspSoftwareSerial::UART &serial, uint8_t bmsAddress, String bmsName, bool &serialClaimed) {
    _Serial = &serial;
    _SerialClaimed = &serialClaimed;
    _bmsAddress = bmsAddress;
    _bmsName = bmsName;
    _lastData.address = bmsAddress;
    _lastData.connected = false;
}

void SeplosComm::AttachConsole(HardwareSerial &console) {
    Console = &console;
}

uint16_t SeplosComm::calculateChecksum(uint8_t *data, uint8_t len) {
    uint16_t checksum = 0;
    for (uint8_t i = 0; i < len; i++) {
        checksum += data[i];
    }
    return checksum;
}

bool SeplosComm::sendCommand(uint8_t cmd, uint8_t *response, uint8_t &responseLen, uint16_t timeout) {
    if (_Serial == nullptr) {
        if (Console) Console->printf("%d [SEPLOS_%s] Serial not configured\n", millis(), _bmsName.c_str());
        return false;
    }
    
    // Claim serial
    if (_SerialClaimed == nullptr || *_SerialClaimed) {
        if (Console) Console->printf("%d [SEPLOS_%s] Serial already claimed\n", millis(), _bmsName.c_str());
        return false;
    }
    *_SerialClaimed = true;
    
    // Build command frame: 7E [ADDR] [CMD] [LEN] [DATA...] [CHK_H] [CHK_L] 68
    uint8_t frame[64];
    uint8_t frameLen = 0;
    
    frame[frameLen++] = SEPLOS_START_BYTE;  // Start byte
    frame[frameLen++] = _bmsAddress;        // Address
    frame[frameLen++] = cmd;                 // Command
    frame[frameLen++] = 0x00;                // Length (no data for basic commands)
    
    // Calculate checksum (address + cmd + len)
    uint16_t checksum = calculateChecksum(&frame[1], 3);
    frame[frameLen++] = (checksum >> 8) & 0xFF;  // Checksum high
    frame[frameLen++] = checksum & 0xFF;       // Checksum low
    frame[frameLen++] = SEPLOS_END_BYTE;        // End byte
    
    // Clear receive buffer
    while (_Serial->available()) {
        _Serial->read();
    }
    
    // Send command
    _Serial->write(frame, frameLen);
    _Serial->flush();
    
    if (Console) {
        Console->printf("%d [SEPLOS_%s] Sent cmd 0x%02X to addr %d\n", millis(), _bmsName.c_str(), cmd, _bmsAddress);
    }
    
    // Wait for response
    unsigned long startTime = millis();
    uint8_t responseBuffer[128];
    uint8_t bufferPos = 0;
    bool startFound = false;
    
    while ((millis() - startTime) < timeout) {
        if (_Serial->available()) {
            uint8_t byte = _Serial->read();
            
            if (!startFound) {
                if (byte == SEPLOS_START_BYTE) {
                    startFound = true;
                    bufferPos = 0;
                    responseBuffer[bufferPos++] = byte;
                }
            } else {
                responseBuffer[bufferPos++] = byte;
                
                // Check for end byte
                if (byte == SEPLOS_END_BYTE && bufferPos >= 7) {
                    // Validate frame
                    if (responseBuffer[1] == _bmsAddress) {
                        // Verify checksum
                        uint16_t receivedChecksum = (responseBuffer[bufferPos - 3] << 8) | responseBuffer[bufferPos - 2];
                        uint16_t calculatedChecksum = calculateChecksum(&responseBuffer[1], bufferPos - 4);
                        
                        if (receivedChecksum == calculatedChecksum) {
                            // Copy response (excluding start, end, and checksum bytes)
                            responseLen = bufferPos - 5;  // Exclude start, end, and 2 checksum bytes
                            memcpy(response, &responseBuffer[1], responseLen);  // Skip start byte
                            if (_SerialClaimed) *_SerialClaimed = false;
                            
                            if (Console) {
                                Console->printf("%d [SEPLOS_%s] Received response (len=%d)\n", millis(), _bmsName.c_str(), responseLen);
                            }
                            return true;
                        } else {
                            if (Console) Console->printf("%d [SEPLOS_%s] Checksum error\n", millis(), _bmsName.c_str());
                        }
                    } else {
                        if (Console) Console->printf("%d [SEPLOS_%s] Address mismatch\n", millis(), _bmsName.c_str());
                    }
                    startFound = false;
                    bufferPos = 0;
                }
                
                if (bufferPos >= sizeof(responseBuffer)) {
                    // Buffer overflow
                    startFound = false;
                    bufferPos = 0;
                }
            }
        }
        vTaskDelay(10 / portTICK_PERIOD_MS);
    }
    
    if (_SerialClaimed) *_SerialClaimed = false;
    if (Console) Console->printf("%d [SEPLOS_%s] Timeout waiting for response\n", millis(), _bmsName.c_str());
    return false;
}

bool SeplosComm::parseBasicInfo(uint8_t *data, uint8_t len, SeplosBMSData &bmsData) {
    if (len < 20) {
        return false;
    }
    
    // Parse basic information from Seplos protocol
    // Format: [ADDR] [CMD] [LEN] [DATA...]
    // Data structure (typical Seplos V2 format):
    // - Total voltage (2 bytes, 0.01V resolution)
    // - Current (2 bytes, 0.01A resolution, signed)
    // - SOC (1 byte, 0-100%)
    // - SOH (1 byte, 0-100%)
    // - Cycles (2 bytes)
    // - Remaining capacity (2 bytes, 0.01Ah)
    // - Total capacity (2 bytes, 0.01Ah)
    
    uint8_t pos = 3;  // Skip address, cmd, len
    
    if (pos + 2 <= len) {
        bmsData.totalVoltage = ((data[pos] << 8) | data[pos + 1]) / 100.0f;
        pos += 2;
    }
    
    if (pos + 2 <= len) {
        int16_t currentRaw = (int16_t)((data[pos] << 8) | data[pos + 1]);
        bmsData.current = currentRaw / 100.0f;
        pos += 2;
    }
    
    if (pos + 1 <= len) {
        bmsData.soc = data[pos];
        pos += 1;
    }
    
    if (pos + 1 <= len) {
        bmsData.soh = data[pos];
        pos += 1;
    }
    
    if (pos + 2 <= len) {
        bmsData.cycles = (data[pos] << 8) | data[pos + 1];
        pos += 2;
    }
    
    if (pos + 2 <= len) {
        bmsData.capacityRemaining = ((data[pos] << 8) | data[pos + 1]) / 100.0f;
        pos += 2;
    }
    
    if (pos + 2 <= len) {
        bmsData.capacityTotal = ((data[pos] << 8) | data[pos + 1]) / 100.0f;
        pos += 2;
    }
    
    // Determine charge/discharge state
    bmsData.charging = (bmsData.current > 0.1f);
    bmsData.discharging = (bmsData.current < -0.1f);
    
    return true;
}

bool SeplosComm::parseCellVoltages(uint8_t *data, uint8_t len, SeplosBMSData &bmsData) {
    if (len < 5) {
        return false;
    }
    
    uint8_t pos = 3;  // Skip address, cmd, len
    
    // First byte is cell count
    if (pos + 1 <= len) {
        bmsData.cellCount = data[pos];
        pos += 1;
    }
    
    // Each cell voltage is 2 bytes (0.001V resolution)
    bmsData.cellVoltageMin = 999.0f;
    bmsData.cellVoltageMax = 0.0f;
    float sum = 0.0f;
    
    for (uint8_t i = 0; i < bmsData.cellCount && i < SEPLOS_MAX_CELLS && pos + 2 <= len; i++) {
        uint16_t voltageRaw = (data[pos] << 8) | data[pos + 1];
        bmsData.cellVoltages[i] = voltageRaw / 1000.0f;
        
        if (bmsData.cellVoltages[i] < bmsData.cellVoltageMin) {
            bmsData.cellVoltageMin = bmsData.cellVoltages[i];
        }
        if (bmsData.cellVoltages[i] > bmsData.cellVoltageMax) {
            bmsData.cellVoltageMax = bmsData.cellVoltages[i];
        }
        sum += bmsData.cellVoltages[i];
        pos += 2;
    }
    
    if (bmsData.cellCount > 0) {
        bmsData.cellVoltageAvg = sum / bmsData.cellCount;
    }
    
    return true;
}

bool SeplosComm::parseTemperatures(uint8_t *data, uint8_t len, SeplosBMSData &bmsData) {
    if (len < 5) {
        return false;
    }
    
    uint8_t pos = 3;  // Skip address, cmd, len
    
    // First byte is temperature sensor count
    if (pos + 1 <= len) {
        bmsData.tempCount = data[pos];
        pos += 1;
    }
    
    // Each temperature is 2 bytes (0.1°C resolution, signed)
    bmsData.tempMin = 999.0f;
    bmsData.tempMax = -999.0f;
    float sum = 0.0f;
    
    for (uint8_t i = 0; i < bmsData.tempCount && i < SEPLOS_MAX_TEMPS && pos + 2 <= len; i++) {
        int16_t tempRaw = (int16_t)((data[pos] << 8) | data[pos + 1]);
        bmsData.temperatures[i] = tempRaw / 10.0f;
        
        if (bmsData.temperatures[i] < bmsData.tempMin) {
            bmsData.tempMin = bmsData.temperatures[i];
        }
        if (bmsData.temperatures[i] > bmsData.tempMax) {
            bmsData.tempMax = bmsData.temperatures[i];
        }
        sum += bmsData.temperatures[i];
        pos += 2;
    }
    
    if (bmsData.tempCount > 0) {
        bmsData.tempAvg = sum / bmsData.tempCount;
    }
    
    return true;
}

bool SeplosComm::readBasicInfo(SeplosBMSData &data) {
    uint8_t response[128];
    uint8_t responseLen = 0;
    
    if (sendCommand(SEPLOS_CMD_READ_BASIC_INFO, response, responseLen)) {
        return parseBasicInfo(response, responseLen, data);
    }
    return false;
}

bool SeplosComm::readCellVoltages(SeplosBMSData &data) {
    uint8_t response[128];
    uint8_t responseLen = 0;
    
    if (sendCommand(SEPLOS_CMD_READ_CELL_VOLTAGES, response, responseLen)) {
        return parseCellVoltages(response, responseLen, data);
    }
    return false;
}

bool SeplosComm::readTemperatures(SeplosBMSData &data) {
    uint8_t response[128];
    uint8_t responseLen = 0;
    
    if (sendCommand(SEPLOS_CMD_READ_TEMPERATURES, response, responseLen)) {
        return parseTemperatures(response, responseLen, data);
    }
    return false;
}

bool SeplosComm::readAllData(SeplosBMSData &data) {
    data.address = _bmsAddress;
    data.timestamp = millis();
    
    bool success = true;
    
    // Read basic info
    if (!readBasicInfo(data)) {
        success = false;
        if (Console) Console->printf("%d [SEPLOS_%s] Failed to read basic info\n", millis(), _bmsName.c_str());
    }
    
    vTaskDelay(100 / portTICK_PERIOD_MS);  // Small delay between commands
    
    // Read cell voltages
    if (!readCellVoltages(data)) {
        success = false;
        if (Console) Console->printf("%d [SEPLOS_%s] Failed to read cell voltages\n", millis(), _bmsName.c_str());
    }
    
    vTaskDelay(100 / portTICK_PERIOD_MS);
    
    // Read temperatures
    if (!readTemperatures(data)) {
        success = false;
        if (Console) Console->printf("%d [SEPLOS_%s] Failed to read temperatures\n", millis(), _bmsName.c_str());
    }
    
    if (success) {
        data.connected = true;
        data.lastUpdate = millis();
        _lastData = data;
        
        if (Console) {
            Console->printf("%d [SEPLOS_%s] Data read: SOC=%d%% V=%.2fV I=%.2fA Cells=%d T=%.1f°C\n",
                           millis(), _bmsName.c_str(), data.soc, data.totalVoltage, 
                           data.current, data.cellCount, data.tempAvg);
        }
    } else {
        data.connected = false;
        if (Console) Console->printf("%d [SEPLOS_%s] Partial or failed read\n", millis(), _bmsName.c_str());
    }
    
    return success;
}

SeplosBMSData SeplosComm::getLastData() {
    return _lastData;
}

void SeplosComm::monitorBMS() {
    SeplosBMSData data;
    if (readAllData(data)) {
        _lastData = data;
    }
}

void SeplosComm::monitorBMSCallback(void *pvParameters) {
    SeplosComm *_this = (SeplosComm *)pvParameters;
    
    for (;;) {
        _this->monitorBMS();
        vTaskDelay(SEPLOS_READ_INTERVAL_MS / portTICK_PERIOD_MS);
    }
}

void SeplosComm::start(int core) {
    xTaskCreatePinnedToCore(
        monitorBMSCallback,
        "SeplosBMS",
        4096,
        (void *)this,
        2,
        NULL,
        core
    );
    
    if (Console) {
        Console->printf("%d [SEPLOS_%s] Monitoring task started on core %d\n", millis(), _bmsName.c_str(), core);
    }
}

