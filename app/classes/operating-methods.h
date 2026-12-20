#ifndef OPERATING_METHODS_H
#define OPERATING_METHODS_H

#include <stdint.h>

struct SocLimits {
    float lower;
    float upper;
};

SocLimits resolveSocLimits(float lower, float upper);

inline int applyStandbyDeadband(int watts, int threshold) {
    return watts >= -threshold && watts <= threshold ? 0 : watts;
}

// API control_mode selects a policy, not an inverter hardware mode.
// Add future methods explicitly; unknown values must remain self-consumption.
enum class OperatingMethod : int {
    SelfConsumption = 0,
    GridTarget = 1
};

struct OperatingDecision {
    OperatingMethod method;
    float targetGridW;
    bool batteryExportAllowed;
};

// Prefer a fresh DTSU666 reading; otherwise use inverter grid_power.
// Never invent samples: stale/missing sources yield GridMeasureSource::None.
enum class GridMeasureSource : uint8_t {
    None = 0,
    Meter = 1,
    Inverter = 2
};

struct GridMeasure {
    GridMeasureSource source;
    float gridW;     // export-limit / feedforward: meter Pt or inverter grid_power
    float controlW;  // closed-loop: meter Pa+Pb+Pc, else same as gridW
};

OperatingDecision selectOperatingMethod(int requestedMethod, float cloudTargetW,
                                       uint32_t receivedAt, uint32_t now,
                                       uint32_t staleAfterMs, float localTargetW);

// Resolve household grid power for method 0 / grid-target control.
// Sign convention: import positive. Meter Pt/phases already use that; inverter
// grid_power must be normalized at ingest (Sofar 0x0488 is export-positive raw).
GridMeasure resolveControlGridW(uint32_t now,
                                uint32_t meterLastvalue, float meterPt,
                                float meterPa, float meterPb, float meterPc,
                                uint32_t meterStaleMs,
                                uint32_t invGridTs, float invGridW,
                                uint32_t inverterStaleMs);

// Clamp discharge to measured household net demand unless export was explicitly
// authorized. This cannot curtail independent PV or eliminate sampling transients.
float limitBatteryExport(float requestedW, float gridW, float batteryW,
                         bool telemetryFresh, bool exportAllowed,
                         float importReserveW = 0.0f);

#endif
