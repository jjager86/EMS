# EMS — project conventions for Claude Code

## Commands

- Build: `pio run -e espwroom32`
- Deye variant (compile check): `pio run -e espwroom32-deye`
- Both envs must build green before any commit.
- Flash: `pio run -e espwroom32 -t upload` (COM4), monitor: `pio device monitor -b 115200`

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

- Sofar inverter: RS485 RX16/TX17 @115200, Modbus RTU.
- Seplos BMS: RS485 RX34/TX35 @9600.
- DTSU666 meter: RS485 RX19/TX18 @9600, import-positive sign convention.
- API at https://ems.ef-it.nl — see API_DOCUMENTATION.md.
