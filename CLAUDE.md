# EMS — project conventions for Claude Code

## Commands

- Build: `pio run -e espwroom32`
- Deye variant (compile check): `pio run -e espwroom32-deye`
- Both envs must build green before any commit.
- Flash: `pio run -e espwroom32 -t upload` (COM3), monitor: `pio device monitor -b 115200`

## Stack

- PlatformIO, espressif32@5.4.0 (pinned), Arduino framework, ESP32-WROOM
  (`upesy_wroom` board). FreeRTOS tasks pinned to core 1 mostly.

## Structure rules

- Source root is `app/` (`src_dir` in platformio.ini).
- One translation unit per module: `tasks/foo.h` declares, `tasks/foo.cpp` defines.
  No implementation in headers.
- Shared state: `app/globals.h/.cpp` only. Never `static` globals in headers.
- Serial logging: `Console0` (defined in common.h); respect `g_api_debug_level`.
- All RS485/Modbus access wraps in `BusLock` (`app/classes/rs485_lock.h`) with
  the per-bus mutex from `globals.h` (sofarBusMutex / seplosBusMutex / meterBusMutex).
- `batteryCloudDataQueue` is a pure API→control mailbox (API writes with
  xQueueOverwrite, everyone else peeks). Control-loop derived values go to the
  guarded `ControlState` struct, written only by the battery-control task.

## Conventions

- Conventional commit messages.
- Secrets only in `app/config/config-secrets.h` (gitignored);
  `config-secrets.example.h` is the committed template.
- Inverter drivers: Sofar (default) and Deye (`INVERTER_DRIVER_DEYE=1`,
  env `espwroom32-deye`) — compile-time selection in `tasks/sofarcomm.cpp`.

## Hardware

- Sofar inverter: hardware UART2, RS485 RX16/TX17 @115200 8N1, Modbus RTU.
  Register 0x0404 is read-only. Passive setpoints use FC16 at 0x1187 (six words).
- Seplos BMS: RS485 RX34/TX35 @9600.
- DTSU666 meter: RS485 RX19/TX18 @9600, import-positive sign convention.
- API at https://ems.ef-it.nl — see API_DOCUMENTATION.md.

## Web UI / OTA / settings

- `tasks/websrv.cpp` owns the HTTP server (built-in `WebServer`, sync) and
  ArduinoOTA; a dedicated low-priority task pumps `handleClient()` at 2ms.
  The task waits for WiFi internally — start it from setup() unconditionally.
- Every route (incl. the `/update` POST handlers) requires basic auth
  (user "admin", `OTA_PASSWORD` from config-secrets.h).
- HTML pages live in `tasks/web-pages.h` as PROGMEM raw literals with
  `%PLACEHOLDER%` substitution via `renderPage(page, "KEY|value|...")`.
- Runtime-tunable settings: `classes/settings-store.*` (NVS namespace
  `ems_web`). The grid controller reads `settingsStore.get()` live each
  cycle — compile-time constants in config.h are only the defaults.

## Remote diagnostics (agents / operators)

- Structured state: `GET /api/debug` (basic auth) — method, grid source,
  setpoints, PI/standby reason, telemetry ages, build/ELF id, recent log lines.
  Lighter summary also on `GET /api/status`.
- Live serial mirror: Telnet on `TELNET_PORT` (default **23**). Password prompt
  uses the same `OTA_PASSWORD` (cleartext on LAN — keep on trusted networks).
  One client; mirrors `Console0` (UART + inverter/BMS logs). Not a remote shell/GDB.
- Example (replace IP/password; do not commit secrets):

```bash
curl -su admin:"$OTA_PASSWORD" http://172.16.254.30/api/debug
# Windows PowerShell: curl.exe is fine; or Invoke-RestMethod -Uri ... -Credential ...
telnet 172.16.254.30 23
```

- USB serial remains available: `pio device monitor -b 115200`.
