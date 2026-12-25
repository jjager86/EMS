"""Run with python3 test/test_household_load.py after building espwroom32.

Compile the firmware's two actual JSON blocks with ArduinoJson on the host.
Only platform values, formatting and unrelated device/cloud metadata are stubbed.
"""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def source(path):
    return (ROOT / path).read_text(encoding="utf-8")


def block(text, start, end):
    first = text.index(start)
    return text[first:text.index(end, first) + len(end)]


api = source("app/tasks/api-optimized.cpp")
config = source("app/config/config.h")
cpp = r'''
#include "operating-methods.h"
#include <ArduinoJson.h>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <string>
static uint32_t now = 40000;
static uint32_t millis() { return now; }
static std::string String(double value, int digits) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", digits, value);
    return buf;
}
static void addCloudMonitor(JsonDocument &) {}
static void addControllerDeviceInfo(JsonDocument &) {}
'''
for name in ("METER_STALE_MS", "INVERTER_CONTROL_STALE_MS"):
    cpp += block(config, "#define " + name, "\n")
cpp += block(source("app/classes/SofarComm-def.h"), "struct inverterdata {", "\n};")
cpp += "\ninverterdata inverterData{};\n"
cpp += block(source("app/config/enums.h"), "struct meterdata\n", "\n};")
cpp += "\nmeterdata meterdata_obj{};\n"
cpp += block(api, "static void addHouseholdLoad(", "\n}")

for function, name, args in [
    ("String getnextQuarterHour()", "quarter", "int socToSend=60, quarterHourPeriod=2; float energyUsage=0.25f;"),
    ("void update(int SOC)", "update", "int SOC=60;"),
]:
    body = block(api[api.index(function):], "JsonDocument doc;", "serializeJson(doc, jsonBody);")
    cpp += "\nstd::string " + name + "() { std::string jsonBody;\n" + args + "\n"
    cpp += body + "\nreturn jsonBody;\n}\n"

cpp += r'''
static int cases;
static void check(const char *source, int watts = -1) {
    ++cases;
    for (auto build : {quarter, update}) {
        JsonDocument doc;
        assert(!deserializeJson(doc, build()));
        assert(doc["SOC"] == 60);
        if (build == quarter) {
            assert(doc["QuarterHourPeriod"] == 2 && doc["EnergyUsage"] == 0.25);
        } else {
            assert(doc["status"] == (inverterData.battery_power < 0 ? "charging" :
                inverterData.battery_power > 0 ? "discharging" : "idle"));
        }
        assert(doc["household_load_source"] == source);
        if (watts < 0) assert(!doc["household_load_w"].is<JsonVariantConst>());
        else assert(doc["household_load_w"].is<int>() && doc["household_load_w"] == watts);
    }
}
int main() {
    auto &inv = inverterData;
    auto &meter = meterdata_obj;
    check("unavailable");
    inv.grid_power_timestamp = inv.battery_power_timestamp =
        inv.pv1_power_timestamp = inv.pv2_power_timestamp = now;
    inv.grid_power = 400;
    inv.battery_power = 200;
    check("inverter", 600); // import and discharge, fresh zero PV
    inv.grid_power = -700;
    inv.battery_power = -300;
    inv.solarpv1_pwr = 1200;
    inv.solarpv2_pwr = 250;
    check("inverter", 450); // export and charge
    meter.pt = 100.5f;
    meter.pa = 99; // prefer Pt over the phase sum
    meter.lastvalue = now - METER_STALE_MS + 1;
    check("meter", 1251);
    meter.lastvalue--;
    check("inverter", 450);
    inv.grid_power_timestamp = now - INVERTER_CONTROL_STALE_MS;
    check("unavailable");
    meter.lastvalue = now;
    check("meter", 1251); // stale inverter grid with a fresh meter
    for (auto stamp : {&inv.battery_power_timestamp, &inv.pv1_power_timestamp,
                       &inv.pv2_power_timestamp}) {
        *stamp = 0;
        check("unavailable");
        *stamp = now - INVERTER_CONTROL_STALE_MS;
        check("unavailable");
        ++*stamp;
        check("meter", 1251);
        *stamp = now;
    }
    meter.pt = -2000;
    check("meter", 0);
    now = 12;
    meter.lastvalue = 0;
    inv.grid_power_timestamp = inv.battery_power_timestamp =
        inv.pv1_power_timestamp = inv.pv2_power_timestamp = UINT32_MAX - 100;
    check("inverter", 450);
    inv.solarpv2_pwr = NAN;
    JsonDocument invalid;
    addHouseholdLoad(invalid);
    assert(invalid["household_load_source"] == "unavailable");
    assert(!invalid["household_load_w"].is<JsonVariantConst>());
    std::printf("%d cases passed on each JSON path, plus nonfinite rejection\n", cases);
}
'''
with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / "household"
    subprocess.run(["g++", "-std=c++11", "-Wall", "-Wextra", "-Werror",
                    "-Iapp/classes", "-I.pio/libdeps/espwroom32/ArduinoJson/src",
                    "app/classes/operating-methods.cpp", "-x", "c++", "-", "-o", str(exe)],
                   cwd=ROOT, input=cpp, text=True, check=True)
    subprocess.run([str(exe)], check=True)
