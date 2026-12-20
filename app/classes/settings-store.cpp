#include "settings-store.h"
#include "../config/config.h"
#include "SofarComm-def.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

SettingsStore settingsStore;

void SettingsStore::begin() {
    Settings defaults{};
    defaults.gridKp = GRID_CTL_KP;
    defaults.gridKi = GRID_CTL_KI;
    defaults.gridEmaAlpha = GRID_CTL_EMA_ALPHA;
    defaults.gridIntegralMaxW = GRID_CTL_INTEGRAL_MAX_W;
    defaults.gridDefaultTargetW = GRID_DEFAULT_TARGET_W;
    defaults.gridControlEnabled = GRID_CONTROL_ENABLED;
    defaults.debugLevel = 1;

    prefs.begin("ems_web", true);  // read-only first
    bool hasKp = prefs.isKey("gridKp");
    if (hasKp) {
        s.gridKp = prefs.getFloat("gridKp", defaults.gridKp);
        s.gridKi = prefs.getFloat("gridKi", defaults.gridKi);
        s.gridEmaAlpha = prefs.getFloat("gridEmaAlpha", defaults.gridEmaAlpha);
        s.gridIntegralMaxW = prefs.getInt("gridIntMax", defaults.gridIntegralMaxW);
        s.gridDefaultTargetW = prefs.getInt("gridTarget", defaults.gridDefaultTargetW);
        s.gridControlEnabled = prefs.getBool("gridEn", defaults.gridControlEnabled);
        s.debugLevel = prefs.getInt("dbgLevel", defaults.debugLevel);
    } else {
        s = defaults;
    }
    prefs.end();
    // Preserve saved zero/positive user choices. Legacy negative local targets
    // cannot authorize export: migrate only that key to the new import reserve.
    // No blanket reset (PI tuning, enable state and debug level remain intact).
    if (s.gridDefaultTargetW < 0 || s.gridDefaultTargetW > MAX_POWER) {
        s.gridDefaultTargetW = defaults.gridDefaultTargetW;
        prefs.begin("ems_web", false);
        prefs.putInt("gridTarget", s.gridDefaultTargetW);
        prefs.end();
    }
}

bool SettingsStore::updateGrid(float kp, float ki, float alpha, int integralMaxW,
                               int defaultTargetW, bool enabled) {
    if (kp < 0.0f || kp > 10.0f) return false;
    if (ki < 0.0f || ki > 5.0f) return false;
    if (alpha < 0.05f || alpha > 1.0f) return false;
    if (integralMaxW < 0 || integralMaxW > 10000) return false;
    if (defaultTargetW < 0 || defaultTargetW > MAX_POWER) return false;

    s.gridKp = kp;
    s.gridKi = ki;
    s.gridEmaAlpha = alpha;
    s.gridIntegralMaxW = integralMaxW;
    s.gridDefaultTargetW = defaultTargetW;
    s.gridControlEnabled = enabled;
    save();
    return true;
}

bool SettingsStore::updateDebugLevel(int level) {
    if (level < 0 || level > 2) return false;
    s.debugLevel = level;
    save();
    return true;
}

void SettingsStore::reset() {
    prefs.begin("ems_web", false);
    prefs.clear();
    prefs.end();
    begin();  // reload (falls back to compiled defaults)
}

void SettingsStore::save() {
    prefs.begin("ems_web", false);
    prefs.putFloat("gridKp", s.gridKp);
    prefs.putFloat("gridKi", s.gridKi);
    prefs.putFloat("gridEmaAlpha", s.gridEmaAlpha);
    prefs.putInt("gridIntMax", s.gridIntegralMaxW);
    prefs.putInt("gridTarget", s.gridDefaultTargetW);
    prefs.putBool("gridEn", s.gridControlEnabled);
    prefs.putInt("dbgLevel", s.debugLevel);
    prefs.end();
}
