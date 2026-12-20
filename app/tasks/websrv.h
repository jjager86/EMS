#ifndef TASK_WEBSRV_H
#define TASK_WEBSRV_H

// Web server + OTA. Defined in websrv.cpp:
//   GET  /            status dashboard
//   GET  /api/status  JSON live values (dashboard auto-refresh)
//   GET  /api/debug   JSON control diagnostics + recent log lines
//   GET  /settings    grid-control tuning form
//   POST /api/settings  save settings (JSON) — applies immediately
//   DELETE /api/settings  reset to compiled defaults
//   GET  /update      browser firmware upload form
//   POST /update      firmware image (multipart)
// Plus ArduinoOTA (network IDE upload) in parallel.
// Telnet log mirror: DiagConsole on TELNET_PORT (see config.h / CLAUDE.md).

void setup_WebServer();

#endif  // TASK_WEBSRV_H
