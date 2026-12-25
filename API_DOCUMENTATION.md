# EMS firmware API contract

Verified against the current working-tree firmware on 2026-12-12. This is a description of **implemented client behavior**, not a claim that the deployed backend or every deployed device already implements it. Source symbols below are authoritative when firmware changes.

## 1. Scope and conventions

The ESP32 is the HTTP client for the cloud API at **`https://ems.ef-it.nl/api/`**. It adopts, authenticates, requests a control decision, and submits telemetry. All JSON field names and string enum values below are case-sensitive. JSON numbers are unquoted. Examples use synthetic telemetry and placeholder credentials only.

There is a separate, device-hosted HTTP API at **`http://<device-ip>/api/settings`**. It configures local runtime settings; it is not a cloud endpoint and uses different authentication. Firmware upload is outside this contract.

- Grid power: W, **positive = import**, negative = export. `grid_power` is inverter telemetry already normalized to that convention (Sofar raw 0x0488 is export-positive and is negated at ingest); `grid_total_w` and `grid_l1_w`/`grid_l2_w`/`grid_l3_w` are the external DTSU666 meter readings. Do not assume inverter grid power is the three-phase sum.
- Battery power: W, **positive = discharge**, negative = charge. Sofar raw 0x0606 is charge-positive and is negated at ingest to match this convention; the Sofar passive command register 0x1189 remains charge-positive and is inverted again on write.
- PV power: W, normally nonnegative generation.
- SOC/SOH: percent, normally 0–100. Outgoing `battery_soc` / `battery_soh` / `operational_state` are **decimal JSON integers** (aligned with uppercase `SOC`, `cycles`, `battery_cycles`, and `health`).
- `EnergyUsage` is **power in kW**, not integrated kWh, despite its name.
- Energy totals: the API builder treats internal counters as Wh and divides by 1000 to transmit kWh. Register scaling/physical units need hardware verification; this document describes the conversion performed, not a calibration guarantee.
- Uptime fields are device `millis()/1000`, not Unix timestamps. They reset at reboot and wrap with the underlying 32-bit millisecond clock (about 49.7 days).
- “Always sent” describes construction of a request, not validity/freshness of the sensor value. Missing measurements can be zero or last-known values. Most outgoing measurements are not range-checked or freshness-gated.

### Schema / version note (2026-12-12)

Firmware on this date corrects two wire defects. **Backend consumers that assumed the broken encoding must migrate together with this firmware:**

| Field | Pre-fix (broken) | Post-fix (contract) |
|-------|---------------------|------------------------|
| `battery_soc`, `battery_soh`, `operational_state` | Accidental base-2 digit strings embedded as JSON numbers (`String(uint16, 2)` radix), e.g. SOC 75 → `1001011` | Decimal JSON integers, e.g. SOC 75 → `75` |
| `QuarterHourPeriod` | Almost always `0` (read from unused `batteryCloudData` mailbox field) | `0`–`3` from `ControlState` (0=:00–:14, 1=:15–:29, 2=:30–:44, 3=:45–:59) |

No API-version header or field exists; coordinate deployment by build date / `firmware_build` / staged rollout. Command semantics (`gridload`, `control_mode`, `target_grid_power_w`, method 0/1) are unchanged.

### Remaining caveats

1. **Deye is telemetry/decision-only:** it parses the same API contract and computes a setpoint, but its Modbus load-control write is explicitly unimplemented. Successful HTTP requests do not establish Deye actuation.
2. **Backend migration:** if production still decodes base-2 SOC/SOH/state or ignores `QuarterHourPeriod` because it was always zero, update those parsers when this firmware is rolled out.

## 2. Endpoints and credentials

### GET `/api/adopt`

No request body. Explicit application headers:

```http
Content-Type: application/json
X-APIAUTHPIN: <EMS_ADOPT_PIN>
X-MAC: <device-mac-address>
```

`EMS_ADOPT_PIN` comes from the private configuration; it is not a public constant. The MAC is `WiFi.macAddress()` (colon-separated hardware address). No cloud token is required for this initial request.

Required backend success: HTTP **200**, JSON object with a nonempty string `X-APIKEY`:

```json
{"X-APIKEY":"<device-api-key>"}
```

Actual client validation is weaker: it checks that the key exists, then converts it to `String`; it does not explicitly check type or nonempty content. Additional response fields are ignored. No `controller_id`, battery configuration, or BMS configuration is extracted here.

### GET `/api/auth`

No request body. Explicit application header:

```http
X-APIKEY: <device-api-key>
```

No explicit JSON Content-Type is added for this GET. Required backend success: HTTP **200** with the exact string `"TRUE"` and a nonempty string token:

```json
{"AUTHENTICATED":"TRUE","X-AUTHTOKEN":"<auth-token>"}
```

`true`, `"true"`, or numeric truth values are not the accepted authentication flag. The client does not independently validate token type/nonemptiness once the flag matches. A parseable nonmatching flag terminates this authentication attempt:

```json
{"AUTHENTICATED":"FALSE"}
```

Credentials are persisted in device NVS namespace `ems_api` (`api_key`, `auth_token`) and loaded on boot. A nonempty existing token makes `auth()` skip the network. There is no expiry/refresh-token field or proactive expiry handling. A 401 from a cloud POST clears the persisted token, revokes the cloud operating method, and initiates authentication again. A 401 from `/api/auth` does **not** clear the API key or automatically re-adopt.

### POST `/api/getNextQuarterHour`

Explicit application headers:

```http
Content-Type: application/json
X-AUTHTOKEN: <auth-token>
```

No API key or device ID is included in this body. The backend must associate the token with the controller.

### POST `/api/update`

Firmware v1.3.0 adds a nested `monitor` snapshot. An optional boolean
`firmware_pending` in a successful response triggers a separate authenticated
HTTPS fetch from `GET /api/firmware`. The admin endpoint is
`/api/admin/controllers/{id}/management` (GET status, POST schedule, DELETE cancel).
See [cloud management setup and API examples](cloud/README.md).

Explicit application headers:

```http
Content-Type: application/json
ap-key: <device-api-key>
X-AUTHTOKEN: <auth-token>
```

The key header really is `ap-key`, not `X-APIKEY`. The token header is **not** `authentication`. No controller/battery/inverter IDs are sent in the body; backend association must come from credentials. HTTP **200** alone means success to this client. The response body is not parsed; it may be empty or, for example:

```json
{"ok":true}
```

Other 2xx codes, including 201 and 204, are not treated as success. HTTP transport headers such as Host and Content-Length are supplied by HTTPClient, not an additional application contract. No Accept header, Bearer scheme, API-version header, idempotency key, or request ID is explicitly added.

## 3. Shared outgoing telemetry

From v1.3.4, both `/api/update` and `/api/getNextQuarterHour` include
`household_load_source`. A fresh meter total (under 5 seconds) gives `meter`.
Otherwise a fresh inverter grid reading (under 30 seconds) gives `inverter`.
The optional `household_load_w` estimates gross household demand in whole watts.
It adds signed grid import, signed battery discharge and both PV channels,
clamps negative totals to zero and rounds to the nearest watt.
If neither grid source qualifies, battery power or either PV channel is missing
or at least 30 seconds old, or the sum is nonfinite, the source is
`unavailable` and the watt field is omitted. Fresh zero PV readings are valid.

Both POST bodies always append these top-level fields:

- `uptime_seconds`: nonnegative integer seconds, `millis()/1000`.
- `firmware_build`: string, compiler `__DATE__ + " " + __TIME__`, e.g. `"Dec 12 2026 11:00:00"`. Not the semantic `FIRMWARE_VERSION`.
- `firmware_build_date`: string `YYYY-MM-DD` derived from the same build date.
- `modbus_connection_status`: string `"unknown"` if inverter timestamp is zero, `"connected"` if its age is strictly below 120000 ms, otherwise `"disconnected"`. This general timestamp is refreshed by individual successful field reads; it does not prove all control measurements are fresh.
- `wifi_ssid`: string network name; this is potentially sensitive site telemetry.
- `wifi_signal`: integer RSSI in dBm, normally negative.
- `wifi_ip`: string local IPv4 address.

Both POST bodies also include all four of the following **only when** `meterdata_obj.lastvalue > 0` and its age is strictly below **5000 ms**:

- `grid_l1_w`, `grid_l2_w`, `grid_l3_w`: numbers, W per phase, import-positive.
- `grid_total_w`: number, W, meter `pt` reading; not recomputed by the API builder from the phase fields.

These meter values are formatted to one decimal place. If the meter is absent/stale, all four keys are omitted, not set to null or zero. The inclusion test is age-based, not a finite-number validation.

## 4. Quarter-hour request body

Always sent in addition to the shared fields:

- `SOC`: integer percent. Takes `ControlState.i_soc` if a mutex-protected read succeeds and that value is nonzero. Otherwise uses inverter SOC if it is greater than zero, or **30** if not. Therefore a real zero SOC can be replaced with 30 here. This is intended to be initial-quarter SOC, not necessarily the live `battery_soc`; the current control loop rebuilds its local cloud snapshot each cycle, so it is not a reliable frozen quarter-start sample.
- `EnergyUsage`: number, signed kW, three decimal places. Uses `ControlState.c_energyusagemutation`; if exactly zero or the mutex read fails, falls back to fresh meter total / 1000, otherwise inverter grid power / 1000. Controller derivation uses current grid power initially, then the mean of a stored start sample and current sample after at least two elapsed minutes. It is not an integrated energy reading or a time-weighted average, and zero also acts as a fallback sentinel.
- `grid_power`: number, inverter grid W, two decimal places.
- `battery_power`: number, battery W, two decimal places.
- `solarpv1_pwr`, `solarpv2_pwr`: numbers, PV W, two decimal places.
- `battery_soc`: integer percent, decimal (same scale as uppercase `SOC`).
- `QuarterHourPeriod`: integer 0–3 from `ControlState.quarter_hour_period` (control task sole writer).

There is no current body variant that omits `EnergyUsage`. These fields remain present even if inverter telemetry is stale. No sample timestamps accompany the measurements, and the inverter values are read individually, not as an atomic sensor snapshot.

### Concrete current-wire request example

Synthetic inverter SOC is 75%, quarter period 2 (:30–:44). A fresh meter is available:

```json
{
  "SOC": 75,
  "EnergyUsage": 0.600,
  "grid_power": 600.00,
  "battery_power": 400.00,
  "solarpv1_pwr": 800.00,
  "solarpv2_pwr": 200.00,
  "battery_soc": 75,
  "QuarterHourPeriod": 2,
  "grid_l1_w": 600.0,
  "grid_l2_w": 150.0,
  "grid_l3_w": -50.0,
  "grid_total_w": 700.0,
  "uptime_seconds": 3600,
  "firmware_build": "Dec 12 2026 11:00:00",
  "firmware_build_date": "2026-12-12",
  "modbus_connection_status": "connected",
  "wifi_ssid": "example-network",
  "wifi_signal": -60,
  "wifi_ip": "192.0.2.10"
}
```

`EnergyUsage` need not equal `grid_total_w/1000`: a nonzero controller-derived value takes precedence over the meter fallback.

## 5. Quarter-hour response body and scenario selection

### Acceptance gate

Return HTTP **200** and a JSON object containing **`gridload` as a finite JSON number representable as a finite firmware float**. Integers such as `0` are accepted numbers. Missing `gridload`, null, booleans, numeric strings such as `"0"`, nonnumeric values, and values that overflow to infinity do not pass this gate. A body containing only `setpoint` and `timestamp` is **invalid** for this firmware.

All fields below are top-level:

- **`gridload` — required:** number, W, import-positive legacy calculated grid load. Stored as `calc_gridload`; acceptance/diagnostic field, **not** the explicit grid target and not export authorization.
- `localload` — optional: number, W local/household load (normally nonnegative). Converted with `.as<float>()`, stored as `calc_localload`; absent/null defaults to zero.
- `batteryload` — optional: number, W, positive discharge / negative charge. Converted with `.as<float>()`, stored as `calc_batteryload`; absent/null defaults to zero. Legacy diagnostic calculation, **not a direct battery command in the current controllers**.
- `solarload` — optional: number, W PV generation (normally nonnegative). Converted with `.as<float>()`; absent/null defaults to zero.
- `soc` — optional: integer desired SOC percent, converted with `.as<int>()`; absent/null defaults to zero. Stored as `d_soc`, not a target-SOC override of the selected method.
- `tariff` — optional: number, conventionally EUR/kWh, may be negative. Converted with `.as<float>()`; absent/null defaults to zero. The protocol carries no currency metadata.
- `batterycap` — optional: number, battery capacity in Wh by firmware convention. Converted with `.as<float>()`; absent/null defaults to zero. Not a power command.
- `min_soc` — optional: numeric percent; nonnumeric/missing defaults to **30**.
- `max_soc` — optional: numeric percent; nonnumeric/missing defaults to **95**.
- `control_mode` — optional: string. Only exact **`"grid_target"`**, paired with a valid target below, selects method 1. Omitted/unknown/malformed values select method 0.
- `target_grid_power_w` — conditionally required to select method 1: finite JSON number, W, positive import / negative export. Numeric strings, null, booleans and nonfinite values are not accepted as targets. Ignored unless `control_mode` matches exactly. Invalid selection falls back to method 0 without rejecting an otherwise valid `gridload` response.

For the optional legacy numeric fields other than the SOC bounds, the client performs ArduinoJson conversions, not strict type/range/finite validation; do not depend on coercion. The backend should send finite numbers of the documented type. The signs for local/PV load and the capacity/currency units are conventions, not enforced constraints.

SOC bounds are validated as a pair after individual defaults: both must be finite, `min_soc >= 0`, `max_soc <= 100`, and `min_soc < max_soc`. Otherwise **both reset to 30/95**. There is a downstream discrepancy: both inverter controllers treat `min_soc == 0` as unset and actually use 30. For reliable behavior today, use `0 < min_soc < max_soc <= 100`.

Unknown response fields are ignored. In particular, `setpoint`, server `timestamp`, `expires_at`, `valid_until`, `scenario`, `scenario_id`, `operating_method`, numeric `control_mode: 1`, local-settings keys, IDs and BMS definitions are not command inputs. There is no command acknowledgement or echoed scenario ID in the subsequent cloud telemetry.

### Method 0: local self-consumption (default)

Smallest successful response:

```json
{"gridload":0}
```

A new valid response with no valid explicit selection **actively resets** a previously selected cloud target. Method 0 follows household demand with a local nonnegative grid-import reserve. After settings initialization, the compiled default is **+100 W**, unless a saved runtime override exists. It does not permit intentional battery export, although PV surplus can still export when storage/charging is unavailable or limited. It is not a guarantee that every instantaneous physical meter sample remains import-positive.

There is no special `scenario` value to send for method 0. Omitting `control_mode` and `target_grid_power_w` is the supported default form; strings such as `"self_consumption"` merely take the same unrecognized-value fallback path.

### Method 1: explicit cloud grid target

Complete response example authorizing export, subject to local safety constraints:

```json
{
  "gridload": -500,
  "localload": 1000,
  "batteryload": 1500,
  "solarload": 0,
  "soc": 70,
  "tariff": 0.25,
  "batterycap": 10000,
  "min_soc": 30,
  "max_soc": 95,
  "control_mode": "grid_target",
  "target_grid_power_w": -500
}
```

The decisive fields are `control_mode` and `target_grid_power_w`, not the legacy calculated powers. For example, `batteryload: 1500` alone cannot authorize export.

Other valid minimal selections:

```json
{"gridload":0,"control_mode":"grid_target","target_grid_power_w":0}
```

Explicit zero-grid target, no intentional battery export permission. This overrides the local +100 W default; the reserve is **not added** to a cloud target.

```json
{"gridload":1000,"control_mode":"grid_target","target_grid_power_w":1000}
```

Explicit +1000 W import target, no intentional battery export permission. This is not a fixed battery charging command: battery power depends on household demand, PV and measurements.

### Lease, revocation and safety precedence

- Accepted responses are stamped with **local receipt `millis()`**, not server time. The method-1 selection is usable only while that timestamp is nonzero and its age is **strictly below 1800000 ms (30 minutes)**. At expiry, control falls back to method 0 and the live local target.
- **Only a fresh method-1 target strictly below zero grants intentional battery-export authority.** A local negative setting, a legacy negative `gridload`, a positive `batteryload`, or a cached response never grants it.
- A quarter-hour transport/HTTP error, malformed JSON, invalid required `gridload`, or failed request revokes method 1 immediately when detected, even during retries. POST 401 handling also revokes it. Revocation sets method/target to 0/0 in the command mailbox without renewing its timestamp or overwriting the last SOC bounds.
- Observed WiFi loss in the API handler/request path revokes the selection. This is not a synchronous WiFi-event guarantee: the handler can be waiting or blocked on requests/retries. The 30-minute lease is an independent expiry check in the control loop.
- Below minimum SOC the controller may force charging; at minimum SOC it blocks discharge; at maximum SOC it blocks charging. These can prevent achieving the requested grid target. Last accepted bounds remain in the mailbox even after target revocation/expiry.
- Control requires fresh battery power/SOC and either fresh meter or inverter grid power. Inverter sample freshness is **strictly below 30000 ms**, versus the separate 120-second display/reporting status threshold. Missing/stale/invalid control telemetry leads to zero power.
- Sofar uses three-phase PI control when enabled and fresh, otherwise feedforward. Disabling `en` disables PI, **not all battery control**. Power is capped at `MAX_POWER` (currently 5000 W); SOC protection, deadband, dwell time and hardware capability still apply. Deye computes feedforward only and does not write a load command.
- There is no cloud field to bypass safety constraints, change the local reserve, select a fixed-battery-power method, or set a server-controlled lease duration.

## 6. Update request body

Always sent, in addition to the shared telemetry from section 3:

- `SOC`: integer current SOC received from the control task's single-slot update queue. Queue consumption accepts only 0–100. Unlike quarter-hour `SOC`, a queued zero is not replaced with 30.
- `operational_state`: integer inverter state code (driver-specific), decimal. No normalized cloud enum is provided.
- `grid_voltage`: number V, two decimal places.
- `grid_current`: signed number A, two decimal places; raw driver convention, not independently sign-normalized by the API builder.
- `grid_freq`: number Hz, two decimal places.
- `grid_power`, `battery_power`: signed numbers W, two decimal places; signs as in section 1.
- `battery_voltage`: number V, two decimal places.
- `battery_current`: signed number A, two decimal places; raw driver convention. Use battery power/status for the firmware's charging direction classification.
- `battery_soc`, `battery_soh`: integer percentages, decimal.
- `battery_temp`: number degrees Celsius, two decimal places.
- `battery_cycles`: integer cycle count, normal decimal.
- `solarpv1_pwr`, `solarpv2_pwr`: numbers W, two decimal places.
- `status`: exactly `"discharging"` if battery power > 0, `"charging"` if < 0, otherwise `"idle"`. No deadband is applied here; this describes measured power, not a command acknowledgement.
- `recorded_at`: integer `millis()/1000`, **uptime seconds**, not an ISO date or Unix epoch. It may differ slightly from `uptime_seconds` because they are sampled separately.

Conditional energy counters (omitted unless the internal source is **strictly positive**, not sent as null):

- `battery_charged`, `battery_decharged`: numbers, internal value / 1000, nominal cumulative charged/discharged kWh, three decimal places. `decharged` is the actual spelling.
- `energy_selling_total`, `energy_purchase_total`: numbers, internal value / 1000, nominal cumulative export/import kWh, two decimal places.
- `load_today`: number, internal value / 1000, nominal today's load kWh, two decimal places.
- `solar_produced`: number, internal value / 1000, solar energy kWh, two decimal places. The API builder provides no explicit counter-period metadata.

Conditional legacy aliases for compatibility (same source as the corresponding primary field):

- `voltage`: number V, present only if battery voltage > 0.
- `current`: number A, present only if battery current != 0.
- `power`: number W, present only if battery power != 0.
- `temperature`: number degrees Celsius, present only if battery temperature != 0.
- `cycles`: integer, present only if battery cycles > 0.
- `health`: integer percent, normal decimal, present only if battery SOH > 0.
- `energy_stored`: number nominal cumulative charged kWh, three decimals, present only if battery charged counter > 0. **Not** current usable energy or SOC-derived stored energy.

Except `cycles`/`health`/`energy_stored`, these aliases use two decimal places. Conditional omission does not establish a physical zero; it can also mean no initialized/supported reading. Deye's current register list does not populate the energy counters.

### Concrete current-wire update example

Same synthetic telemetry as the quarter-hour example, state 2, SOC 75%, SOH 100%, with all conditional fields present:

```json
{
  "SOC": 75,
  "operational_state": 2,
  "grid_voltage": 230.00,
  "grid_current": 2.61,
  "grid_freq": 50.00,
  "grid_power": 600.00,
  "battery_power": 400.00,
  "battery_voltage": 52.00,
  "battery_current": 7.69,
  "battery_soc": 75,
  "battery_soh": 100,
  "battery_temp": 25.00,
  "battery_cycles": 120,
  "solarpv1_pwr": 800.00,
  "solarpv2_pwr": 200.00,
  "battery_charged": 1234.567,
  "battery_decharged": 1100.123,
  "energy_selling_total": 500.00,
  "energy_purchase_total": 800.00,
  "load_today": 12.50,
  "solar_produced": 8.25,
  "voltage": 52.00,
  "current": 7.69,
  "power": 400.00,
  "temperature": 25.00,
  "cycles": 120,
  "health": 100,
  "energy_stored": 1234.567,
  "status": "discharging",
  "recorded_at": 3600,
  "grid_l1_w": 600.0,
  "grid_l2_w": 150.0,
  "grid_l3_w": -50.0,
  "grid_total_w": 700.0,
  "uptime_seconds": 3600,
  "firmware_build": "Dec 12 2026 11:00:00",
  "firmware_build_date": "2026-12-12",
  "modbus_connection_status": "connected",
  "wifi_ssid": "example-network",
  "wifi_signal": -60,
  "wifi_ip": "192.0.2.10"
}
```

## 7. Timing, retry and cache behavior

### Scheduling

1. On API task startup, load credentials and wait for WiFi in 5-second intervals. Adopt only if the API key is empty. After successful adoption wait about 2 seconds; after failed adoption wait about 10 seconds before the main loop tries again. Failed authentication is retried by the main loop after about 5 seconds.
2. Initial control query is eligible immediately. In steady state the query loop aims at the next quarter-hour boundary minus 5 seconds, with a **minimum scheduled delay of 60 seconds**. Without usable NTP it uses 60 seconds. It does not poll every 7.5 seconds or guarantee one query per minute.
3. A significant inverter grid-power change can interrupt the wait and bypass the nominal minimum interval: absolute delta >= 500 W, or >= 20% when the previous reference magnitude exceeds 10 W. The wait checks roughly every one-second chunk while more than five seconds remain, despite an outdated “every 5 seconds” comment.
4. Scheduler caveat: after minute 45, its next-boundary calculation wraps minute 60 to zero and substitutes a whole 15 minutes for a nonpositive delta. As implemented, the :00 query may be late rather than precisely aligned. Network latency, synchronous calls, backoff and update processing also affect cadence.
5. Last-query time/reference grid power are advanced even after failure (a zero current grid reading does not always replace a previous nonzero reference). The returned body is not re-parsed by the handler.
6. The control task overwrites a single-slot SOC update queue roughly each control iteration; the API task drains it during its loop/waits. Intermediate SOC updates can be replaced. `/api/update` is sent on the first eligible call, a >= 1 percentage-point change since the last successful update, **or** >= 60 seconds since that successful update. The “minimum interval” is not a hard throttle: a SOC change can send earlier. No queued update means no independent timer-driven POST.
7. Last-success SOC/time only advance on HTTP 200. A failed update can therefore be attempted again at the next queue drain without a separate global cooldown. Its recorded last-success time is the timestamp captured before the update/retry loop, not necessarily completion time.

### HTTP attempts

Each HTTPClient has a **12000 ms connection timeout** and **12000 ms response timeout**, with connection reuse enabled. These are not a total end-to-end deadline for retries.

- Adoption/authentication: at most **5 attempts per call**, including the first. Malformed success JSON and HTTP >= 500 retry. Adoption with missing API key, adoption 400/401, authentication flag mismatch, authentication 401, and other errors (including transport failures) end that call. Main-loop retries can still follow.
- Quarter-hour: normally at most **3 attempts**, including the first, for malformed JSON, invalid `gridload`, HTTP >= 500, other HTTP errors and transport failures. HTTP 400 ends the call. Each failed request/invalid response revokes cloud method selection.
- Update: normally at most **5 attempts**, including the first, for HTTP >= 500, other errors and transport failures. HTTP 400 ends the call. A non-401 update failure alone does not revoke an existing control target.
- Quarter-hour/update HTTP 401 clears the token and resets the attempt counter to zero before re-authentication. **Repeated 401 responses with successful authentication can loop beyond the normal attempt limit**; no overall re-authentication cap exists. Authentication itself has its own attempts.
- Ordinary retry backoff starts at 1 second, doubles and caps at a 30-second base. Quarter-hour retries use the server-error multiplier for all retry reasons: start 2 seconds and cap at a 60-second base. Jitter is about ±20% (actual random integer multiplier is -20% through +19%). With current attempt limits, ordinary five-attempt calls use roughly 1/2/4/8-second waits and quarter-hour calls 2/4-second waits, excluding re-authentication behavior.
- There is no Retry-After interpretation, 429-specific handling, or idempotency/deduplication token. Retried updates may be duplicates at the backend. Error response bodies do not carry a parsed machine-readable error contract.

### Cache versus command authority

Successful quarter-hour bodies are retained in RAM. They are **never served instead of a live successful query**. On request failure, if any cache is marked valid, the function may return its old body for diagnostics, but it does **not** republish the old command, refresh its timestamp, or restore export authority. The API handler ignores that returned body.

A 15-minute TTL/same-quarter cache-validation helper exists, but this failure-return path does **not call it**. The diagnostic body can therefore be older than 15 minutes. WiFi-disconnected entry returns an empty body directly. Do not describe this as a 15-minute offline control lease; the control lease and revocation behavior are separate.

## 8. Device-local runtime settings contract

Target **`http://<device-ip>/api/settings`**, HTTP port 80. Authentication is HTTP Basic: username `admin`, password `<OTA_PASSWORD>` from private configuration. It does not use the cloud PIN/key/token. Missing/invalid authentication receives a Basic-auth challenge. Protect this plain-HTTP endpoint on a trusted network; Basic auth is not transport encryption.

### POST `/api/settings` — grid settings

Send `Content-Type: application/json` with all grid parameters (not a partial patch):

```json
{"en":true,"kp":0.8,"ki":0.05,"al":0.6,"im":3000,"tg":100}
```

- `kp`: required number 0–10, proportional gain; compiled default 0.8. Presence of this key selects the grid-settings branch unless `db` is also present.
- `ki`: required number 0–5, integral gain; default 0.05, applied per approximately one-second Sofar control cycle.
- `al`: required number 0.05–1, EMA factor; default 0.6.
- `im`: required nonnegative integer W, integral limit 0–10000; default 3000. The handler uses ArduinoJson default/conversion semantics rather than the explicit integer type check used for `tg`; send an integer.
- `tg`: required JSON integer W, **0–5000** (current `MAX_POWER`); default **100**. This is `gridDefaultTargetW`, the **method-0 local import reserve**. Negative targets and noninteger JSON values are rejected. Sending only `{"tg":100}` does not update anything because `kp` is absent.
- `en`: optional boolean, defaults to **false when omitted from a grid POST**, not to the saved/current value. Compiled reset default is true. Controls Sofar PI enablement, not overall battery enablement.

The +100 W value is local runtime/NVS configuration, not a field sent to or accepted from the cloud API. A fresh explicit cloud target replaces it for method 1; expiry/revocation restores use of the live local setting. Changing `tg` does not revoke an active cloud target.

Settings are persisted in NVS namespace `ems_web` and read live each control cycle; no reboot is needed. Existing saved zero or positive targets are preserved across startup, so a firmware update does not automatically change every device to +100 W. Out-of-range legacy local targets (negative or above MAX_POWER) migrate to the compiled default without resetting other settings. Before `settingsStore.begin()` runs in the WiFi-dependent web task, its settings struct is zero-initialized; the compiled +100 W is not initialized there yet.

### POST `/api/settings` — debug level

```json
{"db":1}
```

`db`: integer 0, 1 or 2; compiled default 1. The parser converts with `.as<int>()`, so the current implementation is weaker than a strict integer schema; use the documented type. Presence of `db` takes precedence over grid fields, so a combined body updates only debug level. Changes apply immediately and persist.

### Responses and reset

Success for either POST: HTTP 200, `{"ok":true}`. HTTP 400 errors are JSON `{"ok":false,"err":"..."}` with one of:

- `no body`
- `bad JSON`
- `level must be 0-2`
- `missing or invalid fields`
- `value out of range`
- `nothing to update`

**DELETE `/api/settings`**, with Basic auth and no body, clears all `ems_web` settings and restores compiled defaults, including +100 W, PI tuning/enable and debug level. It returns HTTP 200 `{"ok":true}` and does not clear cloud credentials in `ems_api`. This is a reset of all local settings, not just the target.

There is no GET `/api/settings` route. `/settings` serves the form; authenticated GET `/api/status` exposes a summary whose `gtgt` is the **local configured target**, not proof of the currently selected cloud target.

Local device diagnostics (not cloud): authenticated **GET `/api/debug`** returns live control state (grid source, method, setpoints, freshness, reason, build/ELF id) plus a short recent log ring. Live log streaming is Telnet on port 23 (OTA password; LAN cleartext). See CLAUDE.md. OTA routes remain outside this cloud contract.

## 9. Backend implementation guidance (recommendations, not extra firmware features)

- Implement the exact four cloud routes and header names above; return HTTP 200 for successful operations. Keep adoption idempotent for the same authorized device, because the client retries without an idempotency key.
- Validate credentials, associate controller/battery/inverter records server-side, and return 401 for expired/revoked tokens. Account for the repeated-401 loop caveat; rate limiting alone is not a firmware fix.
- Send finite JSON numeric `gridload` on every successful optimization response, including method 0. Send exact `control_mode: "grid_target"` plus a finite numeric target only when an explicit target is intended. Keep SOC bounds valid and explicit where safety policy depends on them.
- Accept decimal `battery_soc` / `battery_soh` / `operational_state` and a live `QuarterHourPeriod` 0–3 (see schema note above). During mixed fleet rollout, detect pre-fix devices via oversized “binary-looking” SOC values or permanently-zero period if needed. Use server receipt time for history until an actual wall-clock telemetry field exists.
- Validate raw telemetry independently. Outgoing float `serialized(String(...))` values have no general finite guard; nonfinite float data can produce invalid JSON. Authentication/adoption response types also need strict backend validation even where the client is permissive.
- No version negotiation or per-field freshness exists today. Adding these is a recommendation, not support implied by this contract.
- Redact adoption PINs, keys, tokens and sensitive site telemetry from logs. Current adoption logging includes the PIN and verbose short response logging can include credential-bearing responses; do not enable or share such logs indiscriminately. The HTTP client setup specifies an HTTPS URL but no explicit CA/pinning configuration here; certificate validation must be assessed separately rather than inferred from this contract.

### Suggested contract checks

- Accept `{"gridload":0}` and verify local method 0; reject missing/string/null `gridload` without renewing the command timestamp.
- Accept valid numeric targets only with exact `"grid_target"`; verify zero/positive targets do not grant battery export and negative fresh targets do.
- Verify invalid selection falls back to method 0 even with a legacy nonzero `batteryload`; verify a cached diagnostic body never renews permission.
- Verify cloud expiry at 30 minutes, immediate revocation on detected quarter-hour failure/401, and preserved SOC bounds with default repair of malformed limits.
- Verify meter keys are all omitted when stale; verify decimal SOC/SOH/state and a non-stuck `QuarterHourPeriod` after the 2026-12-12 firmware fix.
- Verify local `tg` accepts integer 0–5000, rejects negatives, requires the grid-settings body, and is neither overwritten by a cloud response nor added to a method-1 target.

These are proposed integration checks. No real backend calls or device actuation were performed to write this document.

## 10. Corrections to the previous documentation

The prior document was not a reliable wire contract. This revision replaces its root `/adopt`, `/auth` and `/update` paths with `/api/...`, removes a literal adoption PIN, corrects the update token header, replaces the unsupported `setpoint`/server-`timestamp` response, and documents the full telemetry payload rather than SOC alone. It also removes the obsolete “EnergyUsage omitted without iSOC” variant, kWh interpretation, 7.5-second polling statement, and assumed database/token-expiry behavior. An internal C++ struct is not the HTTP payload schema. Database designs, server token policy and future safety/transport improvements are not implemented firmware fields.

**2026-12-12 firmware follow-up:** decimal serialization for `battery_soc` / `battery_soh` / `operational_state`, and `QuarterHourPeriod` sourced from `ControlState`. Examples and caveats above reflect post-fix behavior; see the schema/version note in section 1.

## 11. Source references

Paths are relative to the repository root; function names are used so references survive nearby edits.

- [`app/tasks/api-optimized.cpp`](app/tasks/api-optimized.cpp): `setupAPIConfig`, `adopt`, `auth`, `getnextQuarterHour`, `update`, `addControllerDeviceInfo`, `getModbusConnectionStatus`, `configureHTTPClient`, `calculateBackoffDelay`, `isCachedResponseValid`, `revokeOperatingMethod`, `clearAuthToken`, `APIhandler`, `processQueuedUpdates`, `getMillisecondsToNextQuarterHour`, `hasSignificantLoadChange`.
- [`app/config/enums.h`](app/config/enums.h): `batteryclouddata`, `ControlState`, `APIconfig`; [`app/globals.cpp`](app/globals.cpp): zero-initialized cloud/shared state. Struct comments do not override implemented wire conversions.
- [`app/classes/operating-methods.h`](app/classes/operating-methods.h) and [`operating-methods.cpp`](app/classes/operating-methods.cpp): method IDs, lease selection and battery-export limiting.
- [`app/classes/SofarComm-rtos.cpp`](app/classes/SofarComm-rtos.cpp): `setBatteryManagement`, control-derived accounting, queue production, SOC/freshness/actuation constraints, telemetry register map and `setFieldValue`.
- [`app/classes/DeyeComm-rtos.cpp`](app/classes/DeyeComm-rtos.cpp): same contract consumer, driver sign option, absent energy-register entries, and explicit unimplemented actuation notice.
- [`app/classes/SofarComm-def.h`](app/classes/SofarComm-def.h): `inverterdata` field types and `MAX_POWER`; the integer field types explain the `String(value, 2)` radix issue. Arduino-ESP32 `cores/esp32/WString.h` has separate integer `(value, base)` and floating-point `(value, decimalPlaces)` overloads.
- [`app/config/config.h`](app/config/config.h): +100 W default, cloud/meter/inverter freshness intervals and PI defaults. Private credential contents are not part of this document.
- [`app/tasks/websrv.cpp`](app/tasks/websrv.cpp): `checkAuth`, `handleSettingsPost`, `handleSettingsReset`, `handleApiStatus`, route registration.
- [`app/classes/settings-store.h`](app/classes/settings-store.h) and [`settings-store.cpp`](app/classes/settings-store.cpp): persistence, default initialization, target migration and range validation.
- [`platformio.ini`](platformio.ini): Arduino/ESP32 platform pin and ArduinoJson dependency used by the serializer/parser.
