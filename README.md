# EMS — ESP32 Energy Management System

ESP32 firmware that manages a home battery system: reads a Sofar hybrid
inverter and a Seplos BMS over RS485/Modbus, exchanges setpoints with a cloud
API (quarter-hour energy market), displays status on an SSD1306 OLED, and
stabilizes grid export so **L1+L2+L3 = setpoint** using a DTSU666 3-phase meter.

## Hardware wiring

| Device | Bus | Pins (ESP32) | Baud | Protocol |
|---|---|---|---|---|
| Sofar ME3000 inverter | RS485 #1 | RX 16 / TX 17 | 115200 | Modbus RTU |
| Seplos BMS | RS485 #2 | RX 34 / TX 35 | 9600 | Seplos frame |
| DTSU666 3-phase meter | RS485 #3 | RX 19 / TX 18 | 9600 | Modbus RTU |
| SSD1306 OLED 128x32 | I2C | SDA 21 / SCL 22 | — | SSD1306 |

Each RS485 device needs its own transceiver; the three buses are independent
(independent software UARTs and bus mutexes).

## Build / flash / monitor

```bash
pio run                          # build default (Sofar) env
pio run -e espwroom32 -t upload  # flash via COM4
pio device monitor -b 115200     # serial monitor
```

Deye/Sunsynk inverter variant (compile check only, no hardware tested):

```bash
pio run -e espwroom32-deye
```

## Setup

1. Copy `app/config/config-secrets.example.h` to `app/config/config-secrets.h`
   and fill in WiFi credentials, the EMS adopt PIN, and an OTA password.
   The secrets file is gitignored.
2. Build, flash, monitor. First boot: device adopts via PIN (see
   API_DOCUMENTATION.md), credentials persist in NVS across reflashes
   (`esptool erase_flash` wipes them — re-adopt then).
3. Inverter Modbus address and BMS addresses come from the API inventory
   after WiFi+auth are up (falls back to defaults if unreachable).

## Source layout

```
app/
  main.cpp              entry point, task creation, bus mutex setup
  common.h              umbrella includes + externs (no definitions)
  globals.h/.cpp        shared state definitions (single source of truth)
  classes/
    SofarComm-rtos.*    Sofar driver: telemetry tasks + battery control loop
    DeyeComm-rtos.*     Deye/Sunsynk driver (compile-time alternative)
    SeplosComm.*        Seplos BMS driver
    SofarComm-def.h     Sofar register map + shared structs/constants
    rs485_lock.h        BusLock RAII guard for RS485 bus mutexes
  tasks/
    wifi-connection     keep-alive task
    fetch-time-from-ntp NTP time task
    sofarcomm           inverter wiring + deferred bring-up task
    api-optimized       cloud API client (auth/adopt/quarter-hour/update)
    seplos-bms          BMS monitoring + API upload
    meter               DTSU666 3-phase meter client
    display             OLED UI
    websrv              web UI (status/settings) + OTA upload, ArduinoOTA
  classes/settings-store.*  NVS-persisted runtime settings (web-tunable)
  config/
    config.h            feature flags, pins, control tuning constants
    enums.h             shared structs (incl. ControlState)
    queueDefinitions.h  APIUpdateQueue extern
```

## Grid-sum control (L1+L2+L3 = setpoint)

In `control_mode = grid_target`, a PI controller drives the measured 3-phase
grid sum to the target: cloud `target_grid_power_w` when fresh (< 30 min),
else `GRID_DEFAULT_TARGET_W` (default 0 W = zero export). The single-phase
inverter on L1 compensates the other phases automatically — the loop acts on
the sum, whichever phase it flows through. Tuning knobs (`GRID_CTL_KP`,
`GRID_CTL_KI`, EMA alpha, integral clamp) are in `app/config/config.h`.
Without a meter the firmware falls back to single-phase feedforward (sum
invariant not guaranteed). The firmware sends per-phase values
(`grid_l1_w/l2/l3/total_w`) to the API when the meter is fresh.

## Web UI & OTA

Once WiFi is up, the device serves a small control panel (basic auth, user
`admin`, password = `OTA_PASSWORD` from `config-secrets.h`):

| Page | What it does |
|---|---|
| `http://<device-ip>/` (or `http://PWRCTRL-SHS17.local/`) | Status dashboard: grid sum L1+L2+L3, battery, solar, per-phase table, bus/API state. Auto-refresh 5s |
| `/settings` | Grid-controller tuning (Kp, Ki, EMA alpha, integral clamp, default target, on/off) + debug level, saved to NVS, applied live without reboot |
| `/update` | Browser firmware upload (`pio run` then upload `firmware.bin`); device reboots itself |

ArduinoOTA (IDE upload) runs in parallel on port 8266 with the same password.
The IP address is printed on serial at `[WEB] Server started` and on the OLED.

## Serial debug

- `d` or `v` on serial (or the BOOT button, GPIO0): cycle log level
  0 = minimal, 1 = normal, 2 = verbose (per-phase meter lines, request bodies).
- `Free heap:` lines: memory should stay flat over time.

## Conventions

- One translation unit per task: `.h` declares, `.cpp` defines.
- Shared state only via `globals.h/.cpp` — never `static` globals in headers.
- All Modbus/RS485 access goes through `BusLock` (rs485_lock.h).
- Conventional commits; secrets never committed.
