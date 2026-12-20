#ifndef DIAG_CONSOLE_H
#define DIAG_CONSOLE_H

#include <Arduino.h>
#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

// Serial + optional Telnet tee for remote log streaming.
// Writes always go to UART; authenticated Telnet clients get a live mirror.
// A small line ring is kept for GET /api/debug (no full remote GDB).

#ifndef TELNET_PORT
#define TELNET_PORT 23
#endif

#ifndef DIAG_LOG_LINES
#define DIAG_LOG_LINES 24
#endif

#ifndef DIAG_LOG_LINE_LEN
#define DIAG_LOG_LINE_LEN 120
#endif

class DiagConsole : public Stream {
public:
    DiagConsole();

    void begin(unsigned long baud);
    // Starts a low-priority FreeRTOS task that waits for WiFi, then serves Telnet.
    void startTelnetTask(uint16_t port = TELNET_PORT);

    size_t write(uint8_t c) override;
    size_t write(const uint8_t *buffer, size_t size) override;
    int available() override;
    int read() override;
    int peek() override;
    void flush() override;

    // Newest-first: newestIndex 0 is the most recent complete line.
    size_t recentCount() const;
    bool copyRecentLine(size_t newestIndex, char *dest, size_t destLen) const;
    bool telnetClientConnected();
    uint16_t telnetPort() const { return _port; }

private:
    enum class TelnetPhase : uint8_t { Idle, WaitPassword, Authed };

    mutable SemaphoreHandle_t _mutex;
    WiFiServer *_server;
    WiFiClient _client;
    TelnetPhase _phase;
    uint16_t _port;
    char _pwBuf[48];
    uint8_t _pwLen;
    uint8_t _pwFails;
    bool _taskStarted;
    mutable bool _reentrant;  // skip tee/ring if write re-enters (e.g. WiFi logs)

    char _ring[DIAG_LOG_LINES][DIAG_LOG_LINE_LEN];
    uint8_t _ringHead;   // next write slot
    uint8_t _ringCount;
    char _lineBuf[DIAG_LOG_LINE_LEN];
    uint8_t _lineLen;

    void lock() const;
    void unlock() const;
    void appendRingChar(char c);
    // Non-blocking TCP only; drops on backpressure; closes client on hard error.
    void telnetWriteBytes(const uint8_t *data, size_t len);
    void telnetWriteStr(const char *s);
    void closeClient();
    void handleNewClient();
    void handlePasswordByte(char c);
    void replayRingToTelnet();
    void serviceTelnet();

    static void telnetTask(void *param);
};

extern DiagConsole Console0;

#endif  // DIAG_CONSOLE_H
