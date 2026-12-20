#include "operating-methods.h"
#include <algorithm>
#include <cmath>

SocLimits resolveSocLimits(float lower, float upper) {
    // An empty mailbox contains 0/0. A zero lower limit alone is valid.
    if (lower >= 0 && lower < upper && upper <= 100) return {lower, upper};
    return {30.0f, 95.0f};
}

OperatingDecision selectOperatingMethod(int requestedMethod, float cloudTargetW,
                                       uint32_t receivedAt, uint32_t now,
                                       uint32_t staleAfterMs, float localTargetW) {
    // A local setting is never permission to export battery energy.
    OperatingDecision decision{OperatingMethod::SelfConsumption,
        std::isfinite(localTargetW) ? std::max(0.0f, localTargetW) : 0.0f, false};
    switch (static_cast<OperatingMethod>(requestedMethod)) {
        case OperatingMethod::GridTarget:
            if (receivedAt != 0 && uint32_t(now - receivedAt) < staleAfterMs &&
                std::isfinite(cloudTargetW)) {
                decision.method = OperatingMethod::GridTarget;
                decision.targetGridW = cloudTargetW;
                decision.batteryExportAllowed = cloudTargetW < 0.0f;
            }
            break;
        case OperatingMethod::SelfConsumption:
        default:
            break;
    }
    return decision;
}

GridMeasure resolveControlGridW(uint32_t now,
                                uint32_t meterLastvalue, float meterPt,
                                float meterPa, float meterPb, float meterPc,
                                uint32_t meterStaleMs,
                                uint32_t invGridTs, float invGridW,
                                uint32_t inverterStaleMs) {
    GridMeasure out{GridMeasureSource::None, 0.0f, 0.0f};
    const float phaseSum = meterPa + meterPb + meterPc;
    if (meterLastvalue > 0 && uint32_t(now - meterLastvalue) < meterStaleMs &&
        std::isfinite(meterPt) && std::isfinite(phaseSum)) {
        out.source = GridMeasureSource::Meter;
        out.gridW = meterPt;
        out.controlW = phaseSum;
        return out;
    }
    if (invGridTs > 0 && uint32_t(now - invGridTs) < inverterStaleMs &&
        std::isfinite(invGridW)) {
        out.source = GridMeasureSource::Inverter;
        out.gridW = invGridW;
        out.controlW = invGridW;
        return out;
    }
    return out;
}

float limitBatteryExport(float requestedW, float gridW, float batteryW,
                         bool telemetryFresh, bool exportAllowed, float importReserveW) {
    if (!telemetryFresh || !std::isfinite(requestedW) ||
        !std::isfinite(gridW) || !std::isfinite(batteryW)) return 0.0f;
    // Reject overflow as well as NaN/Inf inputs before a caller converts to int.
    const float netDemandW = gridW + batteryW;
    if (!std::isfinite(netDemandW)) return 0.0f;
    if (!exportAllowed && requestedW > 0.0f) {
        if (!std::isfinite(importReserveW)) return 0.0f;
        // Preserve the live import margin even while the PI/EMA still reflects
        // an earlier load. Integer conversion truncates discharge downward.
        return std::min(requestedW, std::max(0.0f, netDemandW - std::max(0.0f, importReserveW)));
    }
    return requestedW;
}
