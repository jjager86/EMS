#ifndef SETTINGS_STORE_H
#define SETTINGS_STORE_H

#include <Arduino.h>
#include <Preferences.h>

// Runtime-tunable settings, persisted in NVS (namespace "ems_web").
// Compile-time constants in config.h remain the defaults; these overrides
// apply at runtime. Access is single-threaded from the web task, but the
// grid controller reads the live values, so getters are cheap copies.
struct Settings {
    // Grid-sum controller
    float gridKp;               // proportional gain
    float gridKi;               // integral gain
    float gridEmaAlpha;         // EMA smoothing (0..1)
    int   gridIntegralMaxW;     // anti-windup clamp (W)
    int   gridDefaultTargetW;   // method-0 import reserve (0..MAX_POWER W, default 100)
    bool  gridControlEnabled;   // master switch

    // Web UI / behavior
    int   debugLevel;           // 0..2 (same as serial 'd' cycle)
};

class SettingsStore {
public:
    void begin();               // load from NVS (falls back to compiled defaults)
    const Settings &get() const { return s; }
    // Update from a parsed form; returns false on out-of-range values.
    bool updateGrid(float kp, float ki, float alpha, int integralMaxW,
                    int defaultTargetW, bool enabled);
    bool updateDebugLevel(int level);
    void reset();               // back to compiled defaults (keeps NVS entry cleared)

private:
    void save();
    Settings s{};
    Preferences prefs;
};

extern SettingsStore settingsStore;   // defined in settings-store.cpp

#endif  // SETTINGS_STORE_H
