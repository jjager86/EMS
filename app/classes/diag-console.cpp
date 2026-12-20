#include "classes/diag-console.h"
#include "config/config-secrets.h"

#include <string.h>

DiagConsole Console0;

DiagConsole::DiagConsole()
    : _mutex(NULL),
      _server(NULL),
      _phase(TelnetPhase::Idle),
      _port(TELNET_PORT),
      _pwLen(0),
      _pwFails(0),
      _taskStarted(false),
      _reentrant(false),
      _ringHead(0),
      _ringCount(0),
      _lineLen(0) {
    memset(_ring, 0, sizeof(_ring));
    memset(_lineBuf, 0, sizeof(_lineBuf));
    memset(_pwBuf, 0, sizeof(_pwBuf));
}

void DiagConsole::begin(unsigned long baud) {
    if (_mutex == NULL) {
        _mutex = xSemaphoreCreateMutex();
    }
    Serial.begin(baud);
}

void DiagConsole::startTelnetTask(uint16_t port) {
    if (_taskStarted) return;
    _port = port;
    _taskStarted = true;
    // 8K: WiFiClient + accept path needs headroom; never put large ring
    // copies on this stack (that was the reboot cause).
    xTaskCreatePinnedToCore(
        telnetTask,
        "telnet",
        8192,
        this,
        1,
        NULL,
        ARDUINO_RUNNING_CORE);
}

void DiagConsole::lock() const {
    if (_mutex) xSemaphoreTake(_mutex, portMAX_DELAY);
}

void DiagConsole::unlock() const {
    if (_mutex) xSemaphoreGive(_mutex);
}

void DiagConsole::appendRingChar(char c) {
    if (c == '\r') return;
    if (c == '\n') {
        memcpy(_ring[_ringHead], _lineBuf, DIAG_LOG_LINE_LEN);
        _ring[_ringHead][DIAG_LOG_LINE_LEN - 1] = '\0';
        _ringHead = (_ringHead + 1) % DIAG_LOG_LINES;
        if (_ringCount < DIAG_LOG_LINES) _ringCount++;
        _lineLen = 0;
        _lineBuf[0] = '\0';
        return;
    }
    if (_lineLen + 1 < DIAG_LOG_LINE_LEN) {
        _lineBuf[_lineLen++] = c;
        _lineBuf[_lineLen] = '\0';
    }
}

void DiagConsole::telnetWriteBytes(const uint8_t *data, size_t len) {
    if (!data || len == 0) return;
    if (!_client || !_client.connected()) {
        if (_phase != TelnetPhase::Idle) closeClient();
        return;
    }
    size_t off = 0;
    while (off < len) {
        int avail = _client.availableForWrite();
        if (avail <= 0) {
            // Backpressure: drop remainder. Never block log producers / telnet task.
            return;
        }
        size_t chunk = (size_t)avail < (len - off) ? (size_t)avail : (len - off);
        size_t wrote = _client.write(data + off, chunk);
        if (wrote == 0) {
            closeClient();
            return;
        }
        off += wrote;
    }
}

void DiagConsole::telnetWriteStr(const char *s) {
    if (!s) return;
    telnetWriteBytes(reinterpret_cast<const uint8_t *>(s), strlen(s));
}

void DiagConsole::closeClient() {
    if (_client) {
        _client.stop();
    }
    _phase = TelnetPhase::Idle;
    _pwLen = 0;
    memset(_pwBuf, 0, sizeof(_pwBuf));
}

void DiagConsole::handleNewClient() {
    if (_server == NULL) return;
    WiFiClient incoming = _server->accept();
    if (!incoming) return;

    if (_client && _client.connected()) {
        // Best-effort busy notice; ignore failure.
        const char busy[] = "Busy - one Telnet session only. Try again later.\r\n";
        if (incoming.availableForWrite() > 0) {
            incoming.write(reinterpret_cast<const uint8_t *>(busy), sizeof(busy) - 1);
        }
        incoming.stop();
        return;
    }

    _client.stop();
    _client = incoming;
    _client.setNoDelay(true);
    _phase = TelnetPhase::WaitPassword;
    _pwLen = 0;
    _pwFails = 0;
    memset(_pwBuf, 0, sizeof(_pwBuf));
    telnetWriteStr("EMS debug console (LAN cleartext Telnet).\r\nPassword: ");
}

void DiagConsole::replayRingToTelnet() {
    // Stream from the ring in place — never copy all lines onto the task stack.
    telnetWriteStr("--- recent ---\r\n");
    const size_t n = _ringCount;
    for (size_t i = 0; i < n; ++i) {
        int idx = (int)_ringHead - (int)n + (int)i;
        while (idx < 0) idx += DIAG_LOG_LINES;
        telnetWriteStr(_ring[idx]);
        telnetWriteStr("\r\n");
    }
    telnetWriteStr("--- live ---\r\n");
}

void DiagConsole::handlePasswordByte(char c) {
    if (c == '\r') return;
    if (c == '\n') {
        _pwBuf[_pwLen] = '\0';
        // Same secret as HTTP basic auth / ArduinoOTA (never logged).
        if (_pwLen > 0 && strcmp(_pwBuf, OTA_PASSWORD) == 0) {
            _phase = TelnetPhase::Authed;
            memset(_pwBuf, 0, sizeof(_pwBuf));
            _pwLen = 0;
            telnetWriteStr("\r\nOK — mirroring serial log. Disconnect to stop.\r\n");
            if (_ringCount > 0) {
                replayRingToTelnet();
            }
        } else {
            _pwFails++;
            memset(_pwBuf, 0, sizeof(_pwBuf));
            _pwLen = 0;
            if (_pwFails >= 3) {
                telnetWriteStr("\r\nAuth failed.\r\n");
                closeClient();
            } else {
                telnetWriteStr("\r\nPassword: ");
            }
        }
        return;
    }
    if (_pwLen + 1 < sizeof(_pwBuf)) {
        _pwBuf[_pwLen++] = c;
    }
}

void DiagConsole::serviceTelnet() {
    handleNewClient();
    if (!_client || !_client.connected()) {
        if (_phase != TelnetPhase::Idle) closeClient();
        return;
    }

    // Cap reads per tick so a flood cannot starve other work under the mutex.
    int budget = 64;
    while (budget-- > 0 && _client.available()) {
        char c = (char)_client.read();
        if (_phase == TelnetPhase::WaitPassword) {
            handlePasswordByte(c);
        }
        // Authed: ignore remote input (log mirror only; no remote shell).
    }
}

void DiagConsole::telnetTask(void *param) {
    DiagConsole *self = static_cast<DiagConsole *>(param);
    while (WiFi.status() != WL_CONNECTED) {
        vTaskDelay(pdMS_TO_TICKS(500));
    }

    self->_server = new WiFiServer(self->_port);
    self->_server->begin();
    self->_server->setNoDelay(true);

    // Avoid using Console0 here during early bring-up races; Serial is fine.
    Serial.printf("[TELNET] Debug console on port %u (password = OTA password)\n",
                  (unsigned)self->_port);

    for (;;) {
        if (WiFi.status() != WL_CONNECTED) {
            self->lock();
            self->closeClient();
            self->unlock();
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }
        self->lock();
        self->serviceTelnet();
        self->unlock();
        vTaskDelay(pdMS_TO_TICKS(20));
    }
}

size_t DiagConsole::write(uint8_t c) {
    return write(&c, 1);
}

size_t DiagConsole::write(const uint8_t *buffer, size_t size) {
    if (!buffer || size == 0) return 0;

    // UART always — even if tee path re-enters (WiFi/TCP internals logging).
    Serial.write(buffer, size);

    if (_reentrant) {
        return size;
    }

    lock();
    _reentrant = true;
    for (size_t i = 0; i < size; ++i) {
        appendRingChar((char)buffer[i]);
    }
    if (_phase == TelnetPhase::Authed) {
        telnetWriteBytes(buffer, size);
    }
    _reentrant = false;
    unlock();
    return size;
}

int DiagConsole::available() {
    return Serial.available();
}

int DiagConsole::read() {
    return Serial.read();
}

int DiagConsole::peek() {
    return Serial.peek();
}

void DiagConsole::flush() {
    Serial.flush();
    // Do not flush the Telnet TCP socket here: WiFiClient::flush() blocks until
    // the send buffer drains and would stall every Console0 producer under lock.
}

size_t DiagConsole::recentCount() const {
    lock();
    size_t n = _ringCount;
    unlock();
    return n;
}

bool DiagConsole::copyRecentLine(size_t newestIndex, char *dest, size_t destLen) const {
    if (!dest || destLen == 0) return false;
    lock();
    bool ok = false;
    if (newestIndex < _ringCount) {
        int idx = (int)_ringHead - 1 - (int)newestIndex;
        while (idx < 0) idx += DIAG_LOG_LINES;
        strncpy(dest, _ring[idx], destLen - 1);
        dest[destLen - 1] = '\0';
        ok = true;
    }
    unlock();
    return ok;
}

bool DiagConsole::telnetClientConnected() {
    lock();
    bool ok = (_phase == TelnetPhase::Authed && _client.connected());
    unlock();
    return ok;
}
