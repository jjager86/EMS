#include "SofarComm-rtos.h"
#include "../config/queueDefinitions.h"
#include "../config/enums.h"
#include "../config/config.h"
#include "../globals.h"
#include "rs485_lock.h"
#include "settings-store.h"
#include <algorithm>
#include <cmath>

SofarComm::SofarComm(){}

// Sofar status register map (file-local — was static in SofarComm-def.h)
static struct mqtt_status_register mqtt_status_reads[] =
{
    { SOFAR_REG_OPERSTATE, 0, "", "operational_state", "", UINT16 },
    { SOFAR_REG_GRIDV, 10, "V", "grid_voltage", "", INT16 },
    { SOFAR_REG_GRIDA, 100, "A", "grid_current", "", INT16 },
    { SOFAR_REG_GRIDFREQ, 100, "Hz", "grid_freq", "", UINT16 },
    { SOFAR_REG_GRIDW, 0.1, "W", "grid_power", "", INT16 },
    { SOFAR_REG_BATTW, 0.1, "W", "battery_power", "", INT16 },
    { SOFAR_REG_BATTV, 10, "V", "battery_voltage", "", INT16 },
    { SOFAR_REG_BATTA, 100, "A", "battery_current", "", INT16 },
    { SOFAR_REG_BATTSOC, 1, "%", "battery_soc", "", UINT16 },
    { SOFAR_REG_BATTSOH, 1, "%", "battery_soh", "", UINT16 },
    { SOFAR_REG_BATTTEMP, 1, "C", "battery_temp", "", INT16 },
    { SOFAR_REG_BATTCYC, 1, "C", "battery_cycles", "", UINT16 },
    { SOFAR_REG_PV1, 0.1, "W", "solarpv1_pwr", "", UINT16 },
    { SOFAR_REG_PV2, 0.1, "W", "solarpv2_pwr", "", UINT16 },
    { SOFAR_REG_BATTCHARGE, 100, "W", "battery_charged", "", UINT32 },
    { SOFAR_REG_BATTDECHARGE, 100, "W", "battery_decharged", "", UINT32 },
    { 0x0692, 10, "W", "energy_selling_total", "", UINT32 },
    { 0x068E, 10, "W", "energy_purchase_total", "", UINT32 },
    { 0x0688, 0.1, "Wh", "load_today", "", UINT32 },
    { 0x0684, 0.1, "Wh", "solar_produced", "", UINT32 }
};

void SofarComm::setFieldValue(const String& mqttname, float val) {
    try {
		this->_inverterData->timestamp = millis();
        if (mqttname == "operational_state") {
            this->_inverterData->operational_state = static_cast<uint16_t>(val);
        } else if (mqttname == "grid_voltage") {
            this->_inverterData->grid_voltage = val;
        } else if (mqttname == "grid_current") {
            this->_inverterData->grid_current = val;
        } else if (mqttname == "grid_freq") {
            this->_inverterData->grid_freq = val;
        } else if (mqttname == "grid_power") {
            this->_inverterData->grid_power = val;
        } else if (mqttname == "battery_power") {
            this->_inverterData->battery_power = val;
        } else if (mqttname == "battery_voltage") {
            this->_inverterData->battery_voltage = val;
        } else if (mqttname == "battery_current") {
            this->_inverterData->battery_current = val;
        } else if (mqttname == "battery_soc") {
            this->_inverterData->battery_soc = static_cast<uint16_t>(val);
        } else if (mqttname == "battery_soh") {
            this->_inverterData->battery_soh = static_cast<uint16_t>(val);
        } else if (mqttname == "battery_temp") {
            this->_inverterData->battery_temp = val;
        } else if (mqttname == "battery_cycles") {
            this->_inverterData->battery_cycles = static_cast<uint16_t>(val);
        } else if (mqttname == "solarpv1_pwr") {
            this->_inverterData->solarpv1_pwr = val;
        } else if (mqttname == "solarpv2_pwr") {
            this->_inverterData->solarpv2_pwr = val;
        } else if (mqttname == "battery_charged") {
            this->_inverterData->battery_charged = static_cast<uint32_t>(val);
        } else if (mqttname == "battery_decharged") {
            this->_inverterData->battery_decharged = static_cast<uint32_t>(val);
        } else if (mqttname == "energy_selling_total") {
            this->_inverterData->energy_selling_total = static_cast<uint32_t>(val);
        } else if (mqttname == "energy_purchase_total") {
            this->_inverterData->energy_purchase_total = static_cast<uint32_t>(val);
        } else if (mqttname == "load_today") {
            this->_inverterData->load_today = static_cast<uint32_t>(val);
        } else if (mqttname == "solar_produced") {
            this->_inverterData->solar_produced = static_cast<uint32_t>(val);
        } else {
            this->Console->printf("%lu [SOFAR] Field '%s' not found\n",
                                   static_cast<unsigned long>(millis()),
                                   mqttname.c_str());
        }
    } catch (...) {
        this->Console->printf("%lu [SOFAR] Error setting field '%s'\n",
                               static_cast<unsigned long>(millis()),
                               mqttname.c_str());
    }
}


void SofarComm::AttachConsole(HardwareSerial &console)
{
	Console = &console;
}



void SofarComm::configure(uint8_t modbusId,String name,int Phase,EspSoftwareSerial::UART &Serial,bool &SerialClaimed,NTPClient &timeClient,inverterdata &inverterData,QueueHandle_t &batteryCloudDataQueue){
	SofarComm::_I.modbusId = modbusId;
	SofarComm::_I.name = name;
	SofarComm::_I.Phase = Phase;
	_Modbus.begin(_I.modbusId, Serial);
	_Serial = &Serial;
	_SerialClaimed = &SerialClaimed;
	_timeClient = &timeClient;
	_inverterData = &inverterData;
	_batteryCloudDataQueue = &batteryCloudDataQueue;
	lastPowerToBattery = 0;
	lastModeChangeMs = 0;
}


void SofarComm::start(int core = APP_CPU_NUM){
	/*xTaskCreatePinnedToCore(
    	this->HeartbeatCallback,           // Task function
      	"HeartbeatInverter",               // Task name
      	2000,                  // Stack size (bytes)
      	(void *)this,                   // Task parameter
      	1,                      // Task priority
      	//&RunStateTask,
	  	NULL,
	  	core
	);*/

	


	
	xTaskCreatePinnedToCore(
      this->RunStateCallback,           // Task function
      "FetchDataFromInverter",               // Task name
      2000,                  // Stack size (bytes)
      (void *)this,                   // Task parameter
      2,                      // Task priority
     //&RunStateTask,
	  	NULL,
	  	core
	);

		xTaskCreatePinnedToCore(
      this->setBatteryManagement,           // Task function
      "setBatteryManagement",               // Task name
      8192,                  // Stack size (bytes)
      (void *)this,                   // Task parameter
      2,                      // Task priority
     //&RunStateTask,
	  	NULL,
	  	core
	);
	                  
   /*xTaskCreatePinnedToCore(
      this->batterySaveCallback,           // Task function
      "BatterySave",               // Task name
      2000,                  // Stack size (bytes)
      (void *)this,                   // Task parameter
      2,                      // Task priority
      //&RunStateTask,
	  	NULL,
	  	core
	);*/

   xTaskCreatePinnedToCore(
      this->sendDataCallback,           // Task function
      "FetchValuesFromInverter",               // Task name
      3000,                  // Stack size (bytes)
      (void *)this,                   // Task parameter
      2,                      // Task priority
      //&RunStateTask,
	  	NULL,
	  	core
	);



}

void SofarComm::UpdateInvStatus(String status, int conn_status)
{
	_I.status = status;
	_I.conn_status = conn_status;
}





// This function is executed when an MQTT message arrives on a topic that we are subscribed to.


void SofarComm::setBatteryManagement(void* pvParameters) {
    SofarComm *_this = (SofarComm *) pvParameters;
    static unsigned long lastNtpNotReadyLog = 0;
    static float gridIntegralW = 0.0f;  // PI integrator for grid-sum control
    const unsigned long NTP_NOT_READY_LOG_INTERVAL_MS = 10000;  // Log at most every 10s

    for (;;) {
        String cmd;
        int fnCode = 0;
        int fnParam; 

		QueueHandle_t queue = *_this->_batteryCloudDataQueue;

		//_this->setMode("PassiveManual");
        // Ensure NTPClient is initialized and updated successfully before continuing
        /*if (_this->_timeClient->getMinutes() > 0) {
			_this->Console->printf("%d [SOFAR_%s] Time Client is zero, backoff 5s\n", millis(), _this->_I.name);
            vTaskDelay(5000 / portTICK_PERIOD_MS);
            continue;
        }
		if (_this->_batteryCloudData->timestamp + 60000 > millis()){
			_this->Console->printf("%d [SOFAR_%s] No CloudData received yet, backoff 5s\n", millis(), _this->_I.name);
			vTaskDelay(5000 / portTICK_PERIOD_MS);
			continue;
		}

		if (_this->_inverterData->timestamp + 60000 > millis()){
			_this->Console->printf("%d [SOFAR_%s] No inverterData received yet, backoff 5s\n", millis(), _this->_I.name);
			vTaskDelay(5000 / portTICK_PERIOD_MS);
			continue;
		}*/

        
		int retryCount = 0;
		if (!_this->_timeClient->isTimeSet()) {
			unsigned long now = millis();
			if (now - lastNtpNotReadyLog >= NTP_NOT_READY_LOG_INTERVAL_MS) {
				_this->Console->printf("%lu [SOFAR_%s] NTP not ready, waiting...\n", (unsigned long)now, _this->_I.name.c_str());
				lastNtpNotReadyLog = now;
			}
			vTaskDelay(1000 / portTICK_PERIOD_MS);
			continue;
		}

		int currentMinute = _this->_timeClient->getMinutes();
		int currentQuarter = currentMinute / 15;  // 0-3 for quarter-hour periods
		int remainingMinutes = 15 - (currentMinute % 15);  // Calculate how many minutes are left in this quarter-hour
		int remainingMinutesInHour = 60 - currentMinute;   // Calculate how many minutes are left in this hour

          // Variable to hold the received data
        batteryclouddata data;
		batteryclouddata origdata;

        // Receive data from the queue
        if (xQueueReceive(queue, &data, portMAX_DELAY) != pdPASS) {
            _this->Console->println("Failed to receive batteryCloudData from queue");
            continue;
        }

		origdata = data;

        // Use the received data
		data.c_soc = static_cast<float>(_this->_inverterData->battery_soc);
		data.quarter_hour_period = currentQuarter;  // Set current quarter-hour period
        float currentSoC = static_cast<float>(data.c_soc);  // Current SoC
        float targetSoC = static_cast<float>(data.d_soc);    // Target SoC for the next quarter-hour
        float batteryCapacity = static_cast<float>(data.battery_capacity); // Battery capacity in watt-hours (example)

		
		 

		// Use grid_power (current power in W) for energy usage calculation
		// grid_power: positive = importing from grid, negative = exporting to grid
		float currentGridPower = static_cast<float>(_this->_inverterData->grid_power);
		
		// Check if we're at the start of a new quarter-hour (remainingMinutes == 15)
		if (remainingMinutes == 15){
			_this->Console->printf("%d [SOFAR_%s] New quarter-hour (period %d), initiate new usage counter\n",millis(), _this->_I.name, currentQuarter);
			_this->loadPowerHourStart = currentGridPower;
			_this->loadPowerHourStartMin = 15 - remainingMinutes;  // Reset to 0 for quarter-hour
			data.i_soc = data.c_soc;
			
		} else {
			if (_this->loadPowerHourStart == 0){
				_this->Console->printf("%d [SOFAR_%s] No loadPowerHourStart, initiate new usage counter on minute %d (quarter %d)\n",millis(), _this->_I.name, currentMinute % 15, currentQuarter);
				_this->loadPowerHourStart = currentGridPower;
				_this->loadPowerHourStartMin = 15 - remainingMinutes;
			}
		}

		// Quarter-hour calculation details (verbose - disabled)
		
		if (data.i_soc == 0){
			data.i_soc = data.c_soc;
			_this->Console->printf("%d [SOFAR_%s] set iSOC to %d from cSOC %d\n",millis(), _this->_I.name,data.i_soc,data.c_soc);

		}

		float calculated_usage = 0;

		// Calculate energy usage for quarter-hour periods using average grid power
		// EnergyUsage should be in kW (power), representing current/expected power consumption
		// grid_power: positive = importing from grid (consuming), negative = exporting to grid (producing)
		if (((15 - remainingMinutes) - _this->loadPowerHourStartMin) >= 2){
			// Calculate average power over the elapsed period for better accuracy
			float elapsedMinutes = (15 - remainingMinutes) - _this->loadPowerHourStartMin;
			float averagePower = (currentGridPower + _this->loadPowerHourStart) / 2.0; // Average of start and current
			
			// Convert average power (W) to kW
			calculated_usage = averagePower / 1000.0; // Convert W to kW
			
			_this->Console->printf("%d [SOFAR_%s] EnergyUsage calculated: %.3f kW (avg power: %.0fW over %.1f min)\n", 
			                        millis(), _this->_I.name, calculated_usage, averagePower, elapsedMinutes);
			
			data.c_energyusagemutation = calculated_usage;
			
		} else {
			// Use current grid_power directly if insufficient data (convert W to kW)
			calculated_usage = currentGridPower / 1000.0; // Convert W to kW (instantaneous power)
			data.c_energyusagemutation = calculated_usage;
			_this->Console->printf("%d [SOFAR_%s] Using current grid_power for EnergyUsage: %.3f kW (insufficient elapsed time: %d min)\n", 
			                        millis(), _this->_I.name, calculated_usage, (15 - remainingMinutes) - _this->loadPowerHourStartMin);
		}
		


		//data.c_energyusagemutation = (currentPowerUsage - _this->loadPowerHourStart) / (((60 - _this->loadPowerHourStartMin) - remainingMinutes) / (60 - _this->loadPowerHourStartMin));
		//data.c_energyusagemutation = ((currentPowerUsage - _this->loadPowerHourStart) / static_cast<float>(((60 - remainingMinutes) - _this->loadPowerHourStartMin) / (60 - _this->loadPowerHourStartMin)));
		// Local load calculation details (verbose - disabled for production)

        // Calculate the amount of energy (in Wh) needed to reach the target SoC
        float requiredEnergyWh = ((targetSoC - currentSoC) / 100) * batteryCapacity;

        // Calculate the power required for the remaining minutes in this quarter-hour
        // Power (W) = Energy (Wh) / Time (h)
        // Convert remainingMinutes to hours: remainingMinutes / 60.0
        float remainingHours = remainingMinutes / 60.0f;
        float powerForRemainingTime = (remainingHours > 0) ? (requiredEnergyWh / remainingHours) : 0;  // Adjust power based on remaining minutes

        // Get the available solar energy in Watts
        int solarEnergyAvailable = 0;//_this->batteryCloudData->calc_solarload;

        // API setpoint is power in W for quarter-hour (target SOC = end of kwartier, not end of hour)
        _this->Console->printf("%lu [SOFAR_%s] SOC %d%%->%d%% API Setpoint: %.0fW, grid target: %.0fW, mode: %d\n",
		                        static_cast<unsigned long>(millis()),
		                        _this->_I.name.c_str(),
		                        (int)currentSoC, (int)targetSoC, data.calc_batteryload,
		                        data.target_grid_power_w, data.control_mode);
		
        // Check if SOC is already at target (within tolerance)
        // If current and target SOC are the same or very close, no charge/discharge needed
        const float SOC_TOLERANCE = 0.5; // 0.5% tolerance
        // Use min_soc from API response (battery settings), default to 30.0 if not set
        float minSOC = (data.min_soc > 0.0f) ? data.min_soc : 30.0f;
        float maxSOC = (data.max_soc > 0.0f) ? data.max_soc : 95.0f;
        float socDifference = std::fabs(currentSoC - targetSoC);
        bool socAtTarget = (socDifference <= SOC_TOLERANCE);
        
        // Negative values = charge (power into battery), Positive values = discharge (power from battery). Setpoint is power in W for quarter-hour.
        int powerToBattery = static_cast<int>(data.calc_batteryload);
        bool gridTargetMode = (data.control_mode == 1);
        if (gridTargetMode) {
            // ----- Grid-sum stabilization: drive L1+L2+L3 to the target -----
            // Target selection: cloud target when fresh, else the local default
            // (0 W = zero export). Import is positive everywhere.
            static float lastTargetW = NAN;
            const Settings &st = settingsStore.get();
            float targetW = st.gridDefaultTargetW;
            bool cloudTargetFresh = (millis() - data.timestamp) < CLOUD_TARGET_STALE_MS
                                    && data.timestamp > 0;
            if (cloudTargetFresh) {
                targetW = data.target_grid_power_w;
            }
            // Target change resets the PI integrator (prevents stale windup)
            if (isnan(lastTargetW) || fabsf(lastTargetW - targetW) > 1.0f) {
                gridIntegralW = 0.0f;
                lastTargetW = targetW;
            }

            bool meterFresh = (millis() - meterdata_obj.lastvalue) < METER_STALE_MS
                              && meterdata_obj.lastvalue > 0;
            if (st.gridControlEnabled && meterFresh) {
                // Closed loop on the 3-phase sum. The single-phase inverter on
                // L1 automatically compensates whatever flows on L2/L3.
                float measuredSumW = meterdata_obj.pa + meterdata_obj.pb + meterdata_obj.pc;
                // EMA smoothing of the measurement
                static float smoothedSumW = NAN;
                if (isnan(smoothedSumW)) smoothedSumW = measuredSumW;
                smoothedSumW = st.gridEmaAlpha * measuredSumW
                               + (1.0f - st.gridEmaAlpha) * smoothedSumW;

                // err > 0: importing more than target -> discharge to offset
                float err = smoothedSumW - targetW;
                gridIntegralW += st.gridKi * err;               // per 1s cycle
                gridIntegralW = std::max(-1.0f * st.gridIntegralMaxW,
                                         std::min(1.0f * st.gridIntegralMaxW, gridIntegralW));
                float raw = st.gridKp * err + gridIntegralW;
                powerToBattery = (int)std::max((float)-MAX_POWER,
                                               std::min((float)MAX_POWER, raw));

                _this->Console->printf("%lu [SOFAR_%s] Grid-sum PI: L1+L2+L3=%.0fW (smooth %.0fW), target %.0fW (%s), err %.0fW, I=%.0fW => battery %dW\n",
                                       static_cast<unsigned long>(millis()),
                                       _this->_I.name.c_str(),
                                       measuredSumW, smoothedSumW, targetW,
                                       cloudTargetFresh ? "cloud" : "local default",
                                       err, gridIntegralW, powerToBattery);
            } else {
                // Meter absent/stale: fall back to the original single-phase
                // feedforward formula (sum invariant NOT guaranteed then).
                if (st.gridControlEnabled && !meterFresh && meterdata_obj.lastvalue > 0) {
                    _this->Console->printf("%lu [SOFAR_%s] Meter stale, grid-sum control degraded to single-phase feedforward\n",
                                           static_cast<unsigned long>(millis()),
                                           _this->_I.name.c_str());
                }
                float currentBatteryPower = static_cast<float>(_this->_inverterData->battery_power);
                float loadMinusSolar = currentGridPower + currentBatteryPower;
                powerToBattery = static_cast<int>(loadMinusSolar - targetW);
                _this->Console->printf("%lu [SOFAR_%s] Grid target control (feedforward): grid %.0fW, battery %.0fW, load-minus-solar %.0fW, target grid %.0fW => battery setpoint %dW\n",
                                       static_cast<unsigned long>(millis()),
                                       _this->_I.name.c_str(),
                                       currentGridPower, currentBatteryPower, loadMinusSolar,
                                       targetW, powerToBattery);
            }
        }
        
        // Enforce minimum SOC: if below minimum, always charge (ignore target if it's also low)
        if (currentSoC < minSOC) {
            // Calculate charge needed to reach minimum SOC
            float socDeficit = minSOC - currentSoC;
            // Proportional charge: more deficit = more charge power
            int minChargePower = static_cast<int>(-1200 - (socDeficit * 50)); // -1200W base + -50W per % below minimum
            minChargePower = std::max(minChargePower, -2500); // Cap at -2500W
            
            // Override API setpoint if it's not charging enough
            if (powerToBattery > minChargePower) {
                _this->Console->printf("%lu [SOFAR_%s] SOC below minimum (%.2f%% < %.2f%%), enforcing charge: %dW\n",
                                       static_cast<unsigned long>(millis()),
                                       _this->_I.name.c_str(),
                                       currentSoC, minSOC, std::abs(minChargePower));
                powerToBattery = minChargePower;
            }
        }
        // If SOC is already at target and above minimum, override API setpoint to 0 (no operation needed)
        else if (currentSoC >= maxSOC && powerToBattery < 0) {
            _this->Console->printf("%lu [SOFAR_%s] SOC above maximum (%.2f%% >= %.2f%%), blocking charge\n",
                                   static_cast<unsigned long>(millis()),
                                   _this->_I.name.c_str(),
                                   currentSoC, maxSOC);
            powerToBattery = 0;
        }
        else if (currentSoC <= minSOC && powerToBattery > 0) {
            _this->Console->printf("%lu [SOFAR_%s] SOC at minimum (%.2f%% <= %.2f%%), blocking discharge\n",
                                   static_cast<unsigned long>(millis()),
                                   _this->_I.name.c_str(),
                                   currentSoC, minSOC);
            powerToBattery = 0;
        }
        else if (!gridTargetMode && socAtTarget && std::fabs(data.calc_batteryload) <= POWER_DEADBAND_STANDBY_W) {
            _this->Console->printf("%lu [SOFAR_%s] SOC at target (%.2f->%.2f, diff: %.2f%%), API setpoint ~0W, standby\n",
                                   static_cast<unsigned long>(millis()),
                                   _this->_I.name.c_str(),
                                   currentSoC, targetSoC, socDifference);
            powerToBattery = 0;
        }
        
        // Validate that we have a valid setpoint from API
        if (data.calc_batteryload == 0.0 && data.timestamp == 0 && !socAtTarget) {
			_this->Console->printf("%lu [SOFAR_%s] WARNING: No API setpoint, using calculated value\n",
                                   static_cast<unsigned long>(millis()),
                                   _this->_I.name.c_str());
            // Fallback to calculated value if API hasn't provided setpoint yet
            if (requiredEnergyWh > 0) {
                powerToBattery = static_cast<int>(powerForRemainingTime);
            } else if (requiredEnergyWh < 0) {
                powerToBattery = static_cast<int>(powerForRemainingTime);
            }
        }

        // Anti-flapping: deadband + hysteresis + minimum dwell time between mode changes
        {
            auto classifyMode = [](int powerW) -> int {
                if (powerW < -POWER_DEADBAND_STANDBY_W) return -1; // charge
                if (powerW > POWER_DEADBAND_STANDBY_W) return 1;   // discharge
                return 0; // standby
            };

            const int appliedPower = _this->lastPowerToBattery;
            const int appliedMode = classifyMode(appliedPower);
            int stabilizedPower = powerToBattery;
            const bool socCritical = (currentSoC < minSOC);

            // Hysteresis: higher threshold to leave standby (except SOC-critical charge)
            if (appliedMode == 0 && !socCritical) {
                if (stabilizedPower < 0 && stabilizedPower > -POWER_HYSTERESIS_ACTIVATE_W) {
                    stabilizedPower = 0;
                } else if (stabilizedPower > 0 && stabilizedPower < POWER_HYSTERESIS_ACTIVATE_W) {
                    stabilizedPower = 0;
                }
            }

            // Never flip directly between charge and discharge — route via standby first.
            // Going to standby is always allowed (stopping is safe); the dwell timer below
            // then governs how soon we may re-activate in the opposite direction.
            int requestedMode = classifyMode(stabilizedPower);
            if (appliedMode != 0 && requestedMode != 0 && appliedMode != requestedMode) {
                _this->Console->printf("%lu [SOFAR_%s] Charge/discharge flip (%dW -> %dW), routing via standby\n",
                                       static_cast<unsigned long>(millis()),
                                       _this->_I.name.c_str(),
                                       appliedPower, stabilizedPower);
                stabilizedPower = 0;
                requestedMode = 0;
            }

            // Minimum dwell time before LEAVING standby (activation). Going to standby is
            // always permitted, so the inverter never gets stuck in a single direction.
            // SOC-critical charge bypasses the dwell timer.
            if (appliedMode == 0 && requestedMode != 0 && !(socCritical && requestedMode == -1)) {
                const unsigned long now = millis();
                const unsigned long elapsed = now - _this->lastModeChangeMs;
                if (_this->lastModeChangeMs > 0 && elapsed < MODE_CHANGE_MIN_INTERVAL_MS) {
                    _this->Console->printf("%lu [SOFAR_%s] Activation delayed (%lus/%lus), staying in standby\n",
                                           static_cast<unsigned long>(now),
                                           _this->_I.name.c_str(),
                                           elapsed / 1000,
                                           MODE_CHANGE_MIN_INTERVAL_MS / 1000);
                    stabilizedPower = 0;
                }
            }

            if (stabilizedPower != powerToBattery) {
                _this->Console->printf("%lu [SOFAR_%s] Setpoint stabilized: %dW -> %dW (applied %dW)\n",
                                       static_cast<unsigned long>(millis()),
                                       _this->_I.name.c_str(),
                                       powerToBattery, stabilizedPower, appliedPower);
            }
            powerToBattery = stabilizedPower;
        }

		//_this->Console->printf("--_this->lastPowerToBattery--> %d <---\n",_this->lastPowerToBattery);	
		//_this->Console->printf("--powerToBattery--> %d <---\n",powerToBattery);	
		

		
        // Check if inverter is in Standby mode and needs to be woken up
        // If SOC is below minimum, we MUST charge, so wake up the inverter if needed
        bool needsToCharge = (powerToBattery <= -POWER_HYSTERESIS_ACTIVATE_W) || (currentSoC < minSOC);
        bool isInStandby = (_this->_I.RunningState == SOFAR_OPER_WAITING);
        
        // Wake up inverter from Standby if we need to charge (especially when SOC is critical)
        if (isInStandby && needsToCharge) {
            _this->Console->printf("%lu [SOFAR_%s] ⚠ Inverter in Standby, waking up for charging (SOC: %.1f%% < min: %.1f%%)\n", 
                                    static_cast<unsigned long>(millis()),
                                    _this->_I.name.c_str(), currentSoC, minSOC);
            
            // Write 0 to operational state register to activate inverter (exit Standby)
            // Value 0 activates the inverter (AUTO mode), allowing it to respond to power commands
            uint8_t wakeResult;
            {
                BusLock wakeLock(sofarBusMutex, pdMS_TO_TICKS(RS485_BUS_TIMEOUT_MS));
                if (!wakeLock) {
                    _this->Console->printf("%lu [SOFAR_%s] RS485 busy, wake deferred\n",
                                           static_cast<unsigned long>(millis()),
                                           _this->_I.name.c_str());
                    wakeResult = 0xE4; // ModbusMaster timeout code: treat as failed, retry next cycle
                } else {
                    wakeResult = _this->_Modbus.writeSingleRegister(SOFAR_REG_OPERSTATE, 0);
                }
            }
            if (wakeResult == _this->_Modbus.ku8MBSuccess) {
                _this->Console->printf("%lu [SOFAR_%s] ✓ Wake command sent, waiting for inverter to activate...\n",
                                       static_cast<unsigned long>(millis()),
                                       _this->_I.name.c_str());
                // Give inverter time to wake up and transition to active state before sending power command
                // The RunStateCallback will update RunningState, but we proceed anyway after delay
                vTaskDelay(2000 / portTICK_PERIOD_MS); // 2 seconds for inverter to wake up
                
                // Note: RunningState might still show Standby here since RunStateCallback runs every 5s
                // But we proceed with the power command anyway - the inverter should accept it if wake was successful
            } else {
                _this->Console->printf("%lu [SOFAR_%s] ✗ Failed to wake inverter from Standby (Modbus error: %d)\n", 
                                       static_cast<unsigned long>(millis()),
                                       _this->_I.name.c_str(), wakeResult);
                _this->Console->printf("%lu [SOFAR_%s] ⚠ Proceeding with power command anyway - inverter may not respond\n", 
                                       static_cast<unsigned long>(millis()),
                                       _this->_I.name.c_str());
            }
        } else if (isInStandby && powerToBattery != 0) {
            // Inverter is in Standby but we have a non-zero setpoint - warn but don't wake (might be intentional)
            _this->Console->printf("%lu [SOFAR_%s] ⚠ Inverter in Standby with setpoint %dW - may not respond\n", 
                                   static_cast<unsigned long>(millis()),
                                   _this->_I.name.c_str(), powerToBattery);
        }
        
        // Update the command based on API setpoint
        // API batteryload convention: Negative = charge (power into battery), Positive = discharge (power from battery)
        if (powerToBattery > 0) {
            cmd = "Desired Power Discharge (obtain from battery)";
            fnCode = SOFAR_PAS_MAXBATPWR;
            fnParam = std::min(powerToBattery, MAX_POWER);
            _this->Console->printf("%lu [SOFAR_%s] DISCHARGE: %dW\n",
                                   static_cast<unsigned long>(millis()),
                                   _this->_I.name.c_str(), fnParam);
        } else if (powerToBattery < 0) {
            cmd = "Desired Power Charge (charge to battery)";
            fnCode = SOFAR_PAS_MAXBATPWR;
            fnParam = std::max(powerToBattery, -MAX_POWER);
            _this->Console->printf("%lu [SOFAR_%s] CHARGE: %dW\n",
                                   static_cast<unsigned long>(millis()),
                                   _this->_I.name.c_str(), fnParam * -1);
        } else {
            _this->Console->printf("%lu [SOFAR_%s] Standby (0W)\n",
                                   static_cast<unsigned long>(millis()),
                                   _this->_I.name.c_str());
			fnCode = SOFAR_PAS_MAXBATPWR;
			fnParam = 0;
		}

data.requested_batteryload = static_cast<float>(fnParam);
        // Publish derived values to ControlState (this task is the sole writer).
        // The old code wrote back into batteryCloudDataQueue, which the API task
        // also overwrites -> a stale derived copy could clobber a fresh cloud setpoint.
        if (controlStateMutex != NULL && xSemaphoreTake(controlStateMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            controlState.c_soc = data.c_soc;
            controlState.i_soc = data.i_soc;
            controlState.quarter_hour_period = data.quarter_hour_period;
            controlState.c_energyusagemutation = data.c_energyusagemutation;
            controlState.requested_batteryload = data.requested_batteryload;
            controlState.last_setpoint = fnParam;
            controlState.timestamp = millis();
            xSemaphoreGive(controlStateMutex);
        }

		// Sofar inverter register 0x1189 convention: positive = charge, negative = discharge (opposite of API)
		int32_t inverterValue = -fnParam;

		if (_this->lastPowerToBattery == fnParam){
			// Send update request to API queue (even if power setpoint hasn't changed)
			// Use xQueueOverwrite to always succeed (we only care about latest SOC value)
			int socToSend = static_cast<int>(currentSoC);
			if (APIUpdateQueue != NULL) {
				xQueueOverwrite(APIUpdateQueue, &socToSend);
			}
			vTaskDelay(1000 / portTICK_PERIOD_MS);
			continue;
		} else {
			const int prevApplied = _this->lastPowerToBattery;
			_this->lastPowerToBattery = fnParam;

			auto modeOf = [](int p) -> int {
				if (p < -POWER_DEADBAND_STANDBY_W) return -1;
				if (p > POWER_DEADBAND_STANDBY_W) return 1;
				return 0;
			};
			if (modeOf(fnParam) != modeOf(prevApplied)) {
				_this->lastModeChangeMs = millis();
			}
			
			// Send update request to API queue when power setpoint changes
			// Use xQueueOverwrite to always succeed (we only care about latest SOC value)
			int socToSend = static_cast<int>(currentSoC);
			if (APIUpdateQueue != NULL) {
				xQueueOverwrite(APIUpdateQueue, &socToSend);
			}
			
			//_this->_batteryCloudData->requested_batteryload = static_cast<float>(fnParam);
		}

        // Sofar passive-mode block 0x1187..0x118C (3 x int32, 6 words):
        //   0x1187 Gdes - desired grid power (fixed limit; not the control value)
        //   0x1189 blo  - battery power setpoint: positive = charge, negative = discharge
        //   0x118B bup  - max charge/discharge power (same setpoint here)
        // Optional 10-word extension would add 0x118D Gdzup / 0x118F Gdzlo
        // (permissible sell/purchase power) - intentionally NOT sent today.
        int32_t Gdes = SOFAR_PAS_GRID_LIMIT_W;
        int32_t blo = inverterValue;
        int32_t bup = inverterValue;

        uint16_t modbus_data[6];
        modbus_data[0] = (uint16_t)(Gdes >> 16);
        modbus_data[1] = (uint16_t)(Gdes & 0xFFFF);
        modbus_data[2] = (uint16_t)(blo >> 16);
        modbus_data[3] = (uint16_t)(blo & 0xFFFF);
        modbus_data[4] = (uint16_t)(bup >> 16);
        modbus_data[5] = (uint16_t)(bup & 0xFFFF);

        uint8_t result;
        for (int i = 0; i < 6; i++) {
			_this->Console->printf("Register 0x%04x with value DEC %d HEX 0x%04x \n",(0x1187+i),modbus_data[i],modbus_data[i]);
            _this->_Modbus.setTransmitBuffer(i, modbus_data[i]);
        }
        // Bus lock for the setpoint write (previously written WITHOUT any bus claim
        // while other tasks were mid-transaction on the same ModbusMaster)
        {
            BusLock setLock(sofarBusMutex, pdMS_TO_TICKS(RS485_BUS_TIMEOUT_MS));
            if (!setLock) {
                _this->Console->printf("%lu [SOFAR_%s] RS485 busy, setpoint write deferred\n",
                                       static_cast<unsigned long>(millis()),
                                       _this->_I.name.c_str());
                vTaskDelay(1000 / portTICK_PERIOD_MS);
                continue;
            }
            result = _this->_Modbus.writeMultipleRegisters(SOFAR_PAS_DESIREDPWR, 6);
        }
        if (result == _this->_Modbus.ku8MBSuccess) {
            _this->Console->printf("%lu [SOFAR_%s] Success on Command 0x%04x@%d\n",
                                   static_cast<unsigned long>(millis()),
                                   _this->_I.name.c_str(), fnCode, _this->_I.modbusId);
        } else {
            _this->Console->printf("%lu [SOFAR_%s] Error on Command 0x%04x@%d with error 0x%04x\n",
                                   static_cast<unsigned long>(millis()),
                                   _this->_I.name.c_str(), fnCode, _this->_I.modbusId, result);
            _this->Console->println(result);
        }

		
        // Delay to run this loop every second
        vTaskDelay(1000 / portTICK_PERIOD_MS);
    }
}



int SofarComm::addStateInfo(String &state, uint16_t reg, float multiplier, const char* Unit, const char* mqttname, ValueType value_type) {
    float val;
	int len;
	len = 1;
    uint8_t result;
	if (value_type == INT32 || value_type == UINT32 || value_type == FLOAT){
		len = 2;
	}
    result = SofarComm::_Modbus.readHoldingRegisters(reg, len);
    if (result == SofarComm::_Modbus.ku8MBSuccess) {
        if (!(state == "{")) {
            state += ",";
        }
        switch (value_type) {
            case UINT32: {  
				uint32_t raw_val = ((uint32_t)SofarComm::_Modbus.getResponseBuffer(0) << 16) | SofarComm::_Modbus.getResponseBuffer(1);
                val = multiplier > 0 ? raw_val / multiplier : raw_val;
                break;
            }
			case INT32: {
                int32_t raw_val = ((int32_t)SofarComm::_Modbus.getResponseBuffer(1) << 16) | SofarComm::_Modbus.getResponseBuffer(0);
                if (multiplier > 0) {
                    val = raw_val / multiplier;
                } else {
                    val = raw_val;
                }
                break;
            }
            
		   case UINT16: {
                uint16_t raw_val = SofarComm::_Modbus.getResponseBuffer(0);
                if (multiplier > 0) {
                    val = raw_val / multiplier;
                } else {
                    val = raw_val;
                }
                break;
            }
            case INT16: {
                int16_t raw_val = (int16_t)SofarComm::_Modbus.getResponseBuffer(0);
                if (multiplier > 0) {
                    val = raw_val / multiplier;
                } else {
                    val = raw_val;
                }
                break;
            }
            case FLOAT: {
                uint32_t raw_val = ((uint32_t)SofarComm::_Modbus.getResponseBuffer(1) << 16) | SofarComm::_Modbus.getResponseBuffer(0);
                val = *((float*)&raw_val);
                break;
            }
        }
        state += "\"" + String(mqttname) + "\":" + String(val);
        //this->Console->printf("Stateinfo: %s = %.2f%s\n", mqttname, val, Unit);
		this->setFieldValue(mqttname, val);
    }
    return 0;
}




void SofarComm::sendDataCallback(void* pvParameters) {
    SofarComm *_this = (SofarComm *) pvParameters;

    for (;;) {
        if (_this->_I.conn_status > 0) {
            // Bus lock for the whole register scan (one claim per scan,
            // like the old bool claim but race-free)
            BusLock lock(sofarBusMutex, pdMS_TO_TICKS(RS485_BUS_TIMEOUT_MS));
            if (!lock) {
                _this->Console->printf("%d [SOFAR_%s] RS485 busy, value scan skipped\n",
                                       millis(), _this->_I.name.c_str());
                vTaskDelay((5000) / portTICK_PERIOD_MS);
                continue;
            }
            // Grouped reads: contiguous register runs (battery block 0x0604..0x060A,
            // grid V/A 0x048D..0x048E) are fetched in ONE Modbus transaction each;
            // scattered registers fall back to single reads. Full scan drops from
            // ~20 transactions to ~11.
            int l;
            String state = "{";
            const int NREGS = (int)(sizeof(mqtt_status_reads) / sizeof(struct mqtt_status_register));

            l = 0;
            while (l < NREGS) {
                // measure the contiguous run starting at l (u16 slots, no 32-bit types)
                int run = 1;
                while (l + run < NREGS &&
                       mqtt_status_reads[l + run].regnum == mqtt_status_reads[l].regnum + run &&
                       mqtt_status_reads[l].value_type != INT32 && mqtt_status_reads[l].value_type != UINT32 &&
                       mqtt_status_reads[l + run].value_type != INT32 && mqtt_status_reads[l + run].value_type != UINT32) {
                    run++;
                }
                if (run >= 2) {
                    // one transaction for the whole run
                    uint8_t result = _this->_Modbus.readHoldingRegisters(mqtt_status_reads[l].regnum, run);
                    if (result == _this->_Modbus.ku8MBSuccess) {
                        for (int k = 0; k < run; k++) {
                            uint16_t raw_val = _this->_Modbus.getResponseBuffer(k);
                            float mult = mqtt_status_reads[l + k].multiplier;
                            float val;
                            if (mqtt_status_reads[l + k].value_type == INT16) {
                                val = (mult > 0) ? ((int16_t)raw_val / mult) : (float)(int16_t)raw_val;
                            } else {
                                val = (mult > 0) ? (raw_val / mult) : (float)raw_val;
                            }
                            if (state.length() > 1) state += ",";
                            state += "\"" + String(mqtt_status_reads[l + k].mqtt_name) + "\":" + String(val);
                            _this->setFieldValue(mqtt_status_reads[l + k].mqtt_name, val);
                        }
                    }
                    l += run;
                } else {
                    _this->addStateInfo(state, mqtt_status_reads[l].regnum, mqtt_status_reads[l].multiplier, mqtt_status_reads[l].unit, mqtt_status_reads[l].mqtt_name, mqtt_status_reads[l].value_type);
                    l++;
                }
                vTaskDelay(MODBUS_INTER_READ_DELAY_MS / portTICK_PERIOD_MS); // settle delay between transactions
            }

            state += "}";
            _this->Console->print(state);

            _this->_I.jsonbuffer = state;
        }
        vTaskDelay((5000) / portTICK_PERIOD_MS);
    }
}


unsigned int SofarComm::batteryWatts(){
	// Battery watts are already in inverterData (updated by sendDataCallback);
	// avoid a nested Modbus transaction here: read the cached value instead.
	unsigned int w = (unsigned int)this->_inverterData->battery_power;
	if(_I.RunningState == SOFAR_STATE_CHARGING) {
		return (w * 10) / 10; // already scaled W
	}
	return w;
}


void SofarComm::RunStateCallback(void* pvParameters){
	SofarComm *_this = (SofarComm *) pvParameters;

	for(;;){
		// Per-transaction bus lock (RAII) — replaces the check-then-set bool claim
		{
			BusLock lock(sofarBusMutex, pdMS_TO_TICKS(RS485_BUS_TIMEOUT_MS));
			if (!lock) {
				_this->Console->printf("%d [SOFAR_%s] RS485 busy, runstate poll skipped\n",
				                       millis(), _this->_I.name.c_str());
				vTaskDelay( 5000 / portTICK_PERIOD_MS);
				continue;
			}
			uint8_t result;
			result = _this->_Modbus.readHoldingRegisters(SOFAR_REG_OPERSTATE, 1);

			_this->Console->printf("%d [SOFAR_%s] Get runstate at Modbus addr %d... ",millis(),_this->_I.name,_this->_I.modbusId);
			if(result == _this->_Modbus.ku8MBSuccess)	{
				_this->_I.conn_status = 1;
				_this->_I.RunningState = _this->_Modbus.getResponseBuffer(0);

				switch(_this->_I.RunningState)	{
					case SOFAR_OPER_WAITING:
						_this->Console->printf("Standby\n");
					break;

					case SOFAR_OPER_GRIDCONN:
						_this->Console->printf("Grid Connected\n");
					break;

					case SOFAR_OPER_DETECT:
						_this->Console->printf("Checking\n");
					break;

					case SOFAR_OPER_SELFCHARGE:
						_this->Console->printf("Charging %0.0dW\n",_this->batteryWatts());
					break;

					case SOFAR_OPER_RECFAULT:
						_this->Console->printf("Recoverable Fault\n");
						_this->UpdateInvStatus(String("Fault"),1);
					break;

					case SOFAR_OPER_PERMFAULT:
						_this->Console->printf("Permanent Fault\n");
						_this->UpdateInvStatus(String("Fault"),1);
					break;

					case SOFAR_OPER_UPGRADE:
						_this->Console->printf("Upgrade in Progress\n");
					break;

					default:
						_this->Console->printf("Unknown\n");
						_this->UpdateInvStatus(String("UNKNOWN?"),1);
					break;
				}
			} else {
				_this->_I.conn_status = 0;
				_this->Console->printf(" unavailable, backoff 5s\n");
				vTaskDelay( 5000 / portTICK_PERIOD_MS);
				continue;
			}
		} // bus lock released

		vTaskDelay((RUNSTATE_INTERVAL) / portTICK_PERIOD_MS);
	}
}

