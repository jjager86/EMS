// Host regression test (no ESP32 hardware required).
// g++ -std=c++11 -Wall -Wextra -Werror -Iapp/classes test/test_operating_methods.cpp app/classes/operating-methods.cpp -o /tmp/ems-method-tests
#include "operating-methods.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>

int main() {
    const auto zeroMin = resolveSocLimits(0, 20);
    assert(zeroMin.lower == 0 && zeroMin.upper == 20);
    assert(resolveSocLimits(0, 100).upper == 100);
    assert(resolveSocLimits(0, 0).lower == 30);
    assert(resolveSocLimits(40, 20).upper == 95);
    assert(resolveSocLimits(NAN, 20).upper == 95);
    assert(resolveSocLimits(10, INFINITY).lower == 30);
    assert(applyStandbyDeadband(-50, 100) == 0);
    assert(applyStandbyDeadband(-100, 100) == 0);
    assert(applyStandbyDeadband(100, 100) == 0);
    assert(applyStandbyDeadband(-101, 100) == -101);
    assert(applyStandbyDeadband(101, 100) == 101);

    const uint32_t ttl = 1800000;
    auto fallback = selectOperatingMethod(0, -2000, 100, 200, ttl, 0);
    assert(fallback.method == OperatingMethod::SelfConsumption);
    assert(!fallback.batteryExportAllowed && fallback.targetGridW == 0);
    assert(!selectOperatingMethod(99, -2000, 100, 200, ttl, 0).batteryExportAllowed);
    assert(!selectOperatingMethod(1, -2000, 0, 200, ttl, 0).batteryExportAllowed);
    assert(!selectOperatingMethod(1, -2000, 100, 100 + ttl, ttl, 0).batteryExportAllowed);
    assert(selectOperatingMethod(1, -2000, 100, 99 + ttl, ttl, 0).batteryExportAllowed);
    assert(selectOperatingMethod(1, -2000, UINT32_MAX - 100, 100, ttl, 0).batteryExportAllowed);
    assert(!selectOperatingMethod(1, NAN, 100, 200, ttl, 0).batteryExportAllowed);
    assert(!selectOperatingMethod(1, INFINITY, 100, 200, ttl, 0).batteryExportAllowed);
    assert(!selectOperatingMethod(1, 0, 100, 200, ttl, 0).batteryExportAllowed);
    assert(!selectOperatingMethod(1, 1000, 100, 200, ttl, 0).batteryExportAllowed);
    assert(selectOperatingMethod(0, 0, 0, 200, ttl, -1000).targetGridW == 0);
    assert(selectOperatingMethod(0, 0, 0, 200, ttl, NAN).targetGridW == 0);
    assert(selectOperatingMethod(0, 0, 0, 200, ttl, 100).targetGridW == 100);

    // 1000 W net household demand: battery cannot deliberately exceed it.
    assert(limitBatteryExport(3000, 400, 600, true, false) == 1000);
    assert(limitBatteryExport(500, 400, 600, true, false) == 500);
    // Load drops while discharging; remove the excess battery contribution.
    assert(limitBatteryExport(3000, -2000, 2500, true, false) == 500);
    // PV surplus is not permission to discharge; charging may absorb surplus.
    assert(limitBatteryExport(3000, -2000, 500, true, false) == 0);
    assert(limitBatteryExport(-1500, -2000, 500, true, false) == -1500);
    assert(limitBatteryExport(3000, 400, 600, true, true) == 3000);
    assert(limitBatteryExport(3000, 400, 600, false, true) == 0);
    assert(limitBatteryExport(-1500, 400, 600, false, false) == 0);
    assert(limitBatteryExport(NAN, 400, 600, true, true) == 0);
    assert(limitBatteryExport(3000, NAN, 600, true, true) == 0);
    assert(limitBatteryExport(3000, 400, INFINITY, true, true) == 0);
    const float huge = std::numeric_limits<float>::max();
    assert(limitBatteryExport(3000, huge, huge, true, true) == 0);
    // Transition from export permission to expiry immediately restores the cap.
    auto expired = selectOperatingMethod(1, -2000, 100, 100 + ttl, ttl, -1000);
    assert(limitBatteryExport(3000, -2000, 2500, true, expired.batteryExportAllowed) == 500);
    // Runtime import reserve caps PI discharge independently of smoothing.
    assert(limitBatteryExport(3000, 400, 600, true, false, 100) == 900);
    assert(limitBatteryExport(3000, 400, 600, true, false, 250) == 750);
    assert(limitBatteryExport(3000, 50, 0, true, false, 100) == 0);
    assert(limitBatteryExport(3000, -2000, 2500, true, false, 100) == 400);
    assert(limitBatteryExport(3000, 400, 600, true, false, 0) == 1000);
    assert(limitBatteryExport(3000, 400, 600, true, false, -100) == 1000);
    assert(limitBatteryExport(3000, 400, 600, true, false, NAN) == 0);
    assert(limitBatteryExport(3000, 400, 600, true, true, 100) == 3000);
    assert(limitBatteryExport(-1500, -2000, 500, true, false, 100) == -1500);
    auto importDefault = selectOperatingMethod(0, -2000, 100, 200, ttl, 100);
    assert(importDefault.targetGridW == 100 && !importDefault.batteryExportAllowed);
    auto expiredImport = selectOperatingMethod(1, -2000, 100, 100 + ttl, ttl, 100);
    assert(expiredImport.targetGridW == 100 && !expiredImport.batteryExportAllowed);

    // Prefer fresh DTSU666; fall back to inverter; invent nothing when both stale.
    // invGridW must already be import-positive (Sofar export-positive raw is negated at ingest).
    const uint32_t meterTtl = 5000;
    const uint32_t invTtl = 30000;
    auto meter = resolveControlGridW(10000, 9000, 300, 100, 100, 100, meterTtl, 9500, 999, invTtl);
    assert(meter.source == GridMeasureSource::Meter && meter.gridW == 300 && meter.controlW == 300);
    auto invOnly = resolveControlGridW(10000, 0, 0, 0, 0, 0, meterTtl, 9000, 450, invTtl);
    assert(invOnly.source == GridMeasureSource::Inverter && invOnly.gridW == 450 &&
           invOnly.controlW == 450);
    // Import above reserve -> discharge allowed; export-like grid + discharge-positive battery caps.
    assert(limitBatteryExport(2000, 450, 0, true, false, 100) == 350);
    auto meterStale = resolveControlGridW(10000, 4000, 300, 100, 100, 100, meterTtl, 9000, 450, invTtl);
    assert(meterStale.source == GridMeasureSource::Inverter && meterStale.gridW == 450);
    auto none = resolveControlGridW(10000, 0, 0, 0, 0, 0, meterTtl, 0, 450, invTtl);
    assert(none.source == GridMeasureSource::None);
    auto invStale = resolveControlGridW(50000, 0, 0, 0, 0, 0, meterTtl, 10000, 450, invTtl);
    assert(invStale.source == GridMeasureSource::None);
    auto badMeter = resolveControlGridW(10000, 9000, NAN, 100, 100, 100, meterTtl, 9000, 450, invTtl);
    assert(badMeter.source == GridMeasureSource::Inverter && badMeter.gridW == 450);

    puts("Operating-method regression tests passed");
}
