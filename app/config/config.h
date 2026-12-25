#ifndef CONFIG
#define CONFIG

// Real credentials live in config-secrets.h (gitignored).
// See config-secrets.example.h for the template.
#include "config-secrets.h"

/**
 * Inverter driver selection (compile-time):
 *   0 = Sofar ME3000 driver (default)
 *   1 = Deye/Sunsynk driver  (build with env espwroom32-deye)
 */
#ifndef INVERTER_DRIVER_DEYE
#define INVERTER_DRIVER_DEYE 0
#endif

// Deye driver: some Deye/Sunsynk firmwares report grid_power with inverted sign.
// Set to true if measured grid_power has the wrong sign for your unit.
#ifndef DEYE_GRID_POWER_INVERT
#define DEYE_GRID_POWER_INVERT false
#endif

// ---------------------------------------------------------------------------
// Grid-sum stabilization (L1+L2+L3 = setpoint)
// ---------------------------------------------------------------------------
#define GRID_CONTROL_ENABLED true      // master switch for the closed loop

// Local household target (W, import positive). Negative local settings are
// clamped to zero; only a fresh explicit API grid target may request export.
#define GRID_DEFAULT_TARGET_W 100

#define CLOUD_TARGET_STALE_MS 1800000  // 30 min: expired API method -> self-consumption
#define INVERTER_CONTROL_STALE_MS 30000 // stale grid/battery/SOC samples -> standby
#define GRID_CTL_EMA_ALPHA 0.6         // EMA smoothing on measured grid sum (0..1)
#define GRID_CTL_KP 0.8                // proportional gain (W setpoint per W error)
#define GRID_CTL_KI 0.05               // integral gain (W setpoint per W error per second)
#define GRID_CTL_INTEGRAL_MAX_W 3000   // anti-windup clamp on the integral term (W)
#define METER_STALE_MS 5000            // meter data older -> fall back to inverter grid_power

/**
 * Set this to false to disable Serial logging
 */
#define DEBUG true

#define DEVICE_NAME "PWRCTRL-SHS17"

// Shown on the OLED splash screen at boot (build date/time come from __DATE__/__TIME__)
#define FIRMWARE_VERSION "v1.3.3"

// Remote serial mirror (DiagConsole Telnet). Cleartext on LAN; auth = OTA password.
#ifndef TELNET_PORT
#define TELNET_PORT 23
#endif

// **********************************
// * WiFi Settings                  *
// **********************************

#define WIFI_NETWORK WIFI_NETWORK_SSID
#define WIFI_PASSWORD WIFI_NETWORK_PASS

// * Wifi timeout in milliseconds
#define WIFI_TIMEOUT 3000
#define WIFI_RECOVER_TIME_MS 20000 // 20 seconds

//Uncomment this to set a static IP instead of DHCP for the ESP (Separate by commas instead of dots)
//#define WIFI_IP 192, 168, 0, 5
//#define WIFI_SUBNET 255, 255, 255, 0
//#define WIFI_GATEWAY 192, 168, 0, 1
//#define WIFI_PRIMARY_DNS 8, 8, 8, 8     //optional
//#define WIFI_SECONDARY_DNS 8, 8, 4, 4   //optional

/**
 * Syncing time with an NTP server
 */
#define NTP_TIME_SYNC_ENABLED true
#define NTP_SERVER "nl.pool.ntp.org"
#define NTP_OFFSET_SECONDS 3600
#define NTP_UPDATE_INTERVAL_MS 60000

// * OTA + web UI auth password (from config-secrets.h, username "admin")
#define SCREEN_WIDTH 128 // OLED display width, in pixels
#define SCREEN_HEIGHT 32 // OLED display height, in pixels
#define OLED_RESET     -1 // Reset pin # (or -1 if sharing Arduino reset pin)
#define SCREEN_ADDRESS 0x3C ///< See datasheet for Address; 0x3D for 128x64, 0x3C for 128x32


// Debug mode toggle (runtime, controlled by BOOT button on GPIO0)
#define DEBUG_BUTTON_PIN 0  // GPIO0 is BOOT button on ESP32-WROOM dev board
#define DEBUG_BUTTON_DEBOUNCE_MS 200  // Debounce time for button press

#endif
