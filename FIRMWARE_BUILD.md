# EMS Controller Firmware – Build Guide

Use this when building the ESP32 EMS controller firmware.

---

## Source layout (this repo)

| Path | Description |
|------|-------------|
| `app/` | Firmware source root (PlatformIO `src_dir`) |
| `app/main.cpp` | Entry point (task creation, bus mutexes) |
| `app/tasks/` | FreeRTOS tasks (.h + .cpp pairs: api-optimized, sofarcomm, seplos-bms, meter, display, ...) |
| `app/classes/` | SofarComm, DeyeComm, SeplosComm, rs485_lock |
| `app/config/` | config.h, enums.h, config-secrets.h (gitignored) |
| `app/globals.h/.cpp` | Shared state definitions |
| `platformio.ini` | Project config (root) |

## Build (PlatformIO)

From the repo root:

```bash
pio run
```

Default environment: **espwroom32** (uPesy ESP32 Wroom DevKit, espressif32@5.4.0 pinned).
The PlatformIO pre-build script `tools/udp_buffer.py` compiles a local copy of
the pinned WiFiUDP implementation with a 1460-byte stack buffer for receive
polling. This avoids repeated heap allocation while TLS is active. Review
the script and the NTP/web task stack sizes before upgrading the ESP32 core.
See [cloud management](cloud/README.md) for staging and testing OTA releases.

Deye inverter driver compile check:

```bash
pio run -e espwroom32-deye
```

Before first build: copy `app/config/config-secrets.example.h` to `app/config/config-secrets.h`
and fill in WiFi credentials / adopt PIN / OTA password (gitignored).

## Upload and monitor

```bash
pio run -t upload
pio device monitor -b 115200
```

## Dependencies

- Arduino framework (ESP32)
- ArduinoJson (API payloads)
- WiFi, HTTPClient, WiFiClientSecure (ESP32 core)
- ModbusMaster / ModbusSlave, EspSoftwareSerial (Sofar/Seplos RS485)
- ESP_WifiManager, NTPClient, PubSubClient, OLED (optional)

## API – match backend expectations

Base URL: `https://ems.ef-it.nl` (prod) or your backend.

### Authentication

| Step | Endpoint | Headers | Response |
|------|----------|---------|----------|
| 1. Adopt | `GET /api/adopt` | `X-MAC`, `X-APIAUTHPIN` | `{"X-APIKEY": "..."}` |
| 2. Auth | `GET /api/auth` | `X-APIKEY` | `{"AUTHENTICATED": "TRUE", "X-AUTHTOKEN": "..."}` |
| 3. Protected | All below | `X-APIKEY` + `X-AUTHTOKEN` (or `ap-key` / `authentication`) | — |

### POST /api/update

**Headers:** `Content-Type: application/json`, `ap-key` (or `X-APIKEY`), `X-AUTHTOKEN` (or `authentication`)

**Body:** `SOC` (0–100) required; optional battery/inverter stats and **controller device info**:

| Field | Type | Description |
|-------|------|-------------|
| `SOC` | float | Battery SOC 0–100 (required) |
| `recorded_at` | int | Unix timestamp (s) |
| `uptime_seconds` | int | Device uptime (s) |
| `firmware_build` | string | `__DATE__` + `" "` + `__TIME__` |
| `firmware_build_date` | string | ISO date `YYYY-MM-DD` |
| `modbus_connection_status` | string | `connected`, `disconnected`, `error`, `unknown` |
| `wifi_ssid` | string | WiFi network name |
| `wifi_signal` | int | WiFi RSSI (dBm) |
| `wifi_ip` | string | Device IP |
| `grid_power`, `battery_power`, `battery_soc`, etc. | — | Inverter stats |
| `load_today`, `energy_selling_total`, `energy_purchase_total`, `solar_produced` | — | Cumulative (kWh) |

The firmware includes all of the above controller device info in every `/api/update` payload.

### POST /api/getNextQuarterHour

**Headers:** Same as `/api/update`.

**Body:** `SOC` (required), `EnergyUsage` (optional), `QuarterHourPeriod`, plus the same controller device info fields as `/api/update`.

**Response:** `timestamp`, `gridload`, `localload`, `batteryload`, `solarload`, `soc`, `tariff`, `batterycap`

### Request frequency

- `/api/update`: max once per minute; when SOC changes ≥1% or every 5 min.
- `/api/getNextQuarterHour`: once per 15 min at :00, :15, :30, :45.

---

## Serial debug level (keystroke)

In the serial monitor (115200 baud), press **`d`** or **`v`** to cycle API log level:

| Level | Effect |
|-------|--------|
| 0 | Minimal (errors only) |
| 1 | Normal (operation + timing, no request/response bodies) |
| 2 | Verbose (includes request and response bodies) |

Boot message: `Serial: press 'd' or 'v' to cycle API debug (0=min 1=normal 2=verbose)`.

---

## Target hardware

- ESP32-WROOM (or compatible; default board: uPesy ESP32 Wroom DevKit)
- RS485 for Sofar inverter + Seplos BMS
- Display optional
