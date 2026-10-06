# EMS Device API Documentation

## Overview
This documentation describes the API endpoints that the EMS (Energy Management System) device expects to interact with on the backend server at `ems.ef-it.nl`. The device is an ESP32-based power controller that manages battery systems and communicates with a cloud-based EMS platform.

## Base URL
```
https://ems.ef-it.nl/
```

## Authentication Flow

The device follows a multi-step authentication process:

### 1. Device Adoption (`/adopt`)
**Purpose**: Register the device with the EMS platform and obtain an API key.

**Method**: `GET`

**Headers**:
- `Content-Type: application/json`
- `X-APIAUTHPIN: {pincode}` - Device pincode (hardcoded as 581278)
- `X-MAC: {mac_address}` - Device MAC address

**Response** (200 OK):
```json
{
  "X-APIKEY": "generated_api_key_here"
}
```

**Error Response**:
- Returns empty or invalid JSON if adoption fails

### 2. Authentication (`/auth`)
**Purpose**: Authenticate the device using the API key and obtain an auth token.

**Method**: `GET`

**Headers**:
- `X-APIKEY: {api_key}` - API key obtained from adoption

**Response** (200 OK):
```json
{
  "AUTHENTICATED": "TRUE",
  "X-AUTHTOKEN": "auth_token_here"
}
```

**Response** (200 OK - Not Authenticated):
```json
{
  "AUTHENTICATED": "FALSE"
}
```

### 3. Get Next Quarter Hour Setpoint (`/api/getNextQuarterHour`)
**Purpose**: Retrieve battery power setpoint for the next quarter-hour (15-minute period) based on current SOC and energy usage.

**Method**: `POST`

**Headers**:
- `Content-Type: application/json`
- `X-AUTHTOKEN: {auth_token}` - Auth token from authentication

**Request Body**:
```json
{
  "SOC": 30,
  "EnergyUsage": 0.375,
  "QuarterHourPeriod": 2
}
```

**Request Body** (when iSOC not set):
```json
{
  "SOC": 30,
  "QuarterHourPeriod": 2
}
```

**Response** (200 OK):
```json
{
  "setpoint": 1500,
  "timestamp": 1640995200
}
```

### 4. Update Device Status (`/update`)
**Purpose**: Send current battery state of charge to the server.

**Method**: `POST`

**Headers**:
- `Content-Type: application/json`
- `ap-key: {api_key}` - API key from adoption
- `authentication: {auth_token}` - Auth token from authentication

**Request Body**:
```json
{
  "SOC": 75
}
```

**Response**: 
- HTTP 200 OK (no specific response body expected)

## Data Structures

### BatteryCloudData
The device maintains the following data structure for battery management:

```cpp
struct batteryclouddata {
  float calc_gridload;           // Calculated grid load (Watts)
  float calc_localload;          // Calculated local load (Watts)
  float calc_batteryload;        // Calculated battery load (Watts)
  float calc_solarload;          // Calculated solar load (Watts)
  float battery_capacity;        // Battery capacity (Wh)
  int d_soc;                     // Desired state of charge (%)
  int c_soc;                     // Current state of charge (%)
  int i_soc;                     // Initial state of charge (%)
  float c_energyusagemutation;   // Extrapolated energy usage this quarter-hour (kWh)
  float cur_tariff;              // Current quarter-hour tariff (€/kWh)
  int quarter_hour_period;       // Current quarter-hour period (0-3)
  float requested_batteryload;   // Requested battery load (Watts)
  unsigned long timestamp;       // Timestamp
};
```

### API Configuration
```cpp
struct APIconfig {
  String apiKey;        // API key from adoption
  String authToken;     // Auth token from authentication
  int status;          // Status: 0=not auth, 1=adopt, 2=auth, 3=provisioned, 4=update
  int pending;         // Pending request flag
  String baseurl;      // Base URL (https://ems.ef-it.nl/)
  String pincode;      // Device pincode (581278)
};
```

## Device Behavior

### Initialization Sequence
1. Device boots and connects to WiFi
2. Attempts adoption with hardcoded pincode (581278)
3. Once adopted, authenticates using obtained API key
4. Begins regular polling for setpoints and sending updates

### API Handler Loop
The device runs a continuous API handler task that:
1. Checks if API key exists, if not attempts adoption
2. Authenticates if not already authenticated
3. Fetches next quarter-hour setpoint every 7.5 seconds
4. Updates device status with current SOC

### Error Handling
- Device retries failed requests after delays
- If WiFi disconnects, device pauses API calls
- Authentication failures trigger re-authentication attempts
- Device logs all API interactions for debugging

## Required Backend Implementation

### Endpoints to Implement

1. **GET /adopt**
   - Validate pincode and MAC address
   - Generate unique API key for device
   - Store device registration
   - Return API key in response

2. **GET /auth**
   - Validate API key
   - Generate auth token with expiration
   - Return authentication status and token

3. **POST /api/getNextQuarterHour**
   - Validate auth token
   - Process SOC and quarter-hour energy usage data
   - Calculate optimal battery setpoint for next 15-minute period
   - Return setpoint value and timestamp

4. **POST /update**
   - Validate API key and auth token
   - Store current SOC data
   - Return success confirmation

### Security Considerations
- API keys should be unique and securely generated
- Auth tokens should have expiration times
- Validate all input data
- Implement rate limiting
- Log all API interactions for monitoring

### Database Schema Suggestions
```sql
-- Devices table
CREATE TABLE devices (
  id INT PRIMARY KEY AUTO_INCREMENT,
  mac_address VARCHAR(17) UNIQUE NOT NULL,
  api_key VARCHAR(64) UNIQUE NOT NULL,
  pincode VARCHAR(10) NOT NULL,
  created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
  last_seen TIMESTAMP
);

-- Auth tokens table
CREATE TABLE auth_tokens (
  id INT PRIMARY KEY AUTO_INCREMENT,
  device_id INT NOT NULL,
  token VARCHAR(128) UNIQUE NOT NULL,
  expires_at TIMESTAMP NOT NULL,
  created_at TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
  FOREIGN KEY (device_id) REFERENCES devices(id)
);

-- Battery data table
CREATE TABLE battery_data (
  id INT PRIMARY KEY AUTO_INCREMENT,
  device_id INT NOT NULL,
  soc INT NOT NULL,
  energy_usage DECIMAL(10,3),
  setpoint INT,
  timestamp TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
  FOREIGN KEY (device_id) REFERENCES devices(id)
);
```

## Testing Recommendations

1. **Unit Tests**: Test each endpoint with valid and invalid data
2. **Integration Tests**: Test the complete authentication flow
3. **Load Tests**: Verify API can handle multiple concurrent devices
4. **Security Tests**: Test authentication bypass attempts
5. **Device Simulation**: Create mock device to test API integration

## Monitoring and Logging

- Log all API requests and responses
- Monitor authentication success/failure rates
- Track device connectivity patterns
- Alert on unusual API usage patterns
- Monitor response times and error rates
