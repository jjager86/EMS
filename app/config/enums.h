#ifndef ENUMS
#define ENUMS

#include <WString.h>   // String members in structs below
#include <stdint.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

struct invmeterdata
{
	float pa;
	float pb;
	bool active;
};

struct pwrsetpoint
{
	int setpoint;
  int last_setpoint;
	unsigned long timestamp;
};

struct batteryclouddata
{
  float calc_gridload;   // Calculated grid load (in Watts)
  float calc_localload;  // Calculated local load (in Watts)
  float calc_batteryload; // Calculated battery load (in Watts)
  float calc_solarload;  // Calculated solar load (in Watts)
  float battery_capacity;  // battery capacity (in Watt/hour)
  int d_soc;             // Desired state of charge (in percentage)
  int c_soc;             // Current state of charge (in percentage)
  int i_soc;             // Initial state of charge (in percentage)
  float c_energyusagemutation;  // Extrapolated energy usage this quarter-hour in kWh (extrapolated from the current quarter-hour)
  float cur_tariff;      // Current quarter-hour tariff (e.g., in €/kWh)
  float requested_batteryload; // Calculated battery load (in Watts)
  float target_grid_power_w; // Desired grid power (W): positive import, negative export
  int control_mode;      // OperatingMethod: 0 = self-consumption, 1 = explicit API grid target
  int quarter_hour_period; // Current quarter-hour period (0-3: 0=:00-:15, 1=:15-:30, 2=:30-:45, 3=:45-:60)
  float min_soc;         // Minimum SOC from battery settings (default: 30.0)
  float max_soc;         // Maximum SOC from battery settings (default: 95.0)
	unsigned long timestamp;
};


struct meterdata
{
	float pt;
	float pa;
	float pb;
	float pc;
	unsigned long lastvalue;
  uint8_t ctr;
};

union FLOAT2INT {
  float value;
  struct {
    uint16_t int0;
    uint16_t int1;
  };
};

struct APIconfig {
  String apiKey;
  String authToken;
  int status; //0 not auth, 1 adopt , 2 auth, 3 prov, 4, update
  int pending;
  String baseurl;
  String pincode;
  int controllerId; // Controller ID from API (set during adoption/auth)
};

// BMS Configuration from API
struct BMSConfig {
  int id;                    // Battery ID from API
  uint8_t rs485Address;      // RS485 address (0-255)
  String name;               // BMS name/identifier
  bool enabled;              // Whether to monitor this BMS
};

// Control-loop derived state, written ONLY by the battery-control task
// (SofarComm/DeyeComm setBatteryManagement). Readers copy it under
// controlStateMutex (see globals.h). Replaces the old pattern of writing
// derived values back into batteryCloudDataQueue (feedback clobber).
struct ControlState {
  int c_soc;                 // current SOC as seen by the control loop
  int i_soc;                 // initial SOC of the current quarter-hour
  int quarter_hour_period;   // 0-3 within the hour
  float c_energyusagemutation; // extrapolated quarter-hour usage (kW)
  float requested_batteryload; // last setpoint written to the inverter (W)
  int last_setpoint;         // last applied power setpoint (W, API convention)
  unsigned long timestamp;

  // Live diagnostics for HTTP /api/debug (and agents). Units: W unless noted.
  int method;                // OperatingMethod (0 self-consumption, 1 grid target)
  uint8_t grid_source;       // GridMeasureSource: 0 none, 1 meter, 2 inverter
  float grid_w;              // preferred grid reading (Pt or inverter)
  float control_w;           // closed-loop measurement (phase sum or inverter)
  float target_grid_w;       // active grid target
  float pi_integral_w;       // PI integrator state (Sofar closed loop)
  float smoothed_grid_w;     // EMA of control_w (NAN if unused)
  int raw_setpoint;          // before anti-flap / dwell clamping
  bool telemetry_fresh;
  bool export_allowed;
  bool grid_ctl_enabled;
  bool cloud_target_fresh;
  int cloud_control_mode;
  float cloud_target_w;
  unsigned long cloud_received_at;
  char reason[48];           // standby / override reason (NUL-terminated)
};

#endif