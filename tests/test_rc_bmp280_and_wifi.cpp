/*
 * Host C++17 unit tests for RC failsafe/normalization, BMP280 compensation,
 * and WiFi AP web server handlers.
 *
 * Build & run with sanitizers:
 *   g++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined \
 *       -Itests/stubs_rc_baro -Iesp8266_flight_controller \
 *       tests/test_rc_bmp280_and_wifi.cpp \
 *       esp8266_flight_controller/rc.cpp \
 *       esp8266_flight_controller/bmp280.cpp \
 *       esp8266_flight_controller/wifi_ap.cpp \
 *       -lm -o /tmp/test_rc_bmp280_and_wifi && /tmp/test_rc_bmp280_and_wifi
 */

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "Arduino.h"
#include "config.h"
#include "types.h"
#include "globals.h"
#include "rc.h"
#include "bmp280.h"
#include "wifi_ap.h"

extern void handleRoot();
extern void handleCmd();
extern void handleSet();

// Mock globals
unsigned long g_mock_millis = 1000;
unsigned long g_mock_micros = 1000000;
MockSerial Serial;
MockWire Wire;
MockWiFi WiFi;

ESP8266WebServer server(80);
FlightData fd{};
EEPROMData eeprom_data{};
PIDController pid_rate_roll{}, pid_rate_pitch{}, pid_rate_yaw{};
PIDController pid_angle_roll{}, pid_angle_pitch{};
RCData rc{};
volatile unsigned long ppm_last_pulse = 0;
volatile uint8_t ppm_channel_index = 0;
volatile uint16_t ppm_buffer[RC_CHANNELS]{};
volatile bool ppm_frame_complete = false;
MotorOutput motors{};
unsigned long last_loop_time = 0;
unsigned long last_telemetry_time = 0;
unsigned long last_led_time = 0;
unsigned long arm_start_time = 0;
unsigned long disarm_start_time = 0;
unsigned long loop_count = 0;
uint8_t led_state = 0;
bool led_on = false;
bool calibration_mode = false;
float accel_cal_sum[3]{};
float gyro_cal_sum[3]{};
float mag_cal_sum[3]{};
uint32_t cal_sample_count = 0;
uint8_t mpu_addr = 0;
bool mpu_found = false;
bool bmp_found = false;
float bmp_pressure = 0;
float bmp_temperature = 0;
float bmp_altitude = 0;
float bmp_sea_level_pressure = 101325.0f;
const char *ap_ssid = "test";
const char *ap_pass = "test";
bool wifi_connected = false;
char serial_cmd_buf[128]{};
uint8_t serial_cmd_len = 0;
bool log_enable = false;
bool crash_detected = false;
float home_lat = 0, home_lon = 0;
bool home_set = false;
float madgwick_beta = 0.1f;

// Mock I2C & serial_cmd hooks
static uint8_t g_bmp_id = 0x58;
static uint8_t g_bmp_cal[26]{};
static uint8_t g_bmp_data[6]{};
static std::string g_last_serial_cmd;

uint8_t i2cReadByte(uint8_t, uint8_t reg) {
    if (reg == 0xD0) return g_bmp_id;
    return 0;
}
void i2cWriteByte(uint8_t, uint8_t, uint8_t) {}
void i2cReadBytes(uint8_t, uint8_t reg, uint8_t count, uint8_t *dest) {
    if (reg == 0x88 && count <= 26) {
        std::memcpy(dest, g_bmp_cal, count);
    } else if (reg == 0xF7 && count <= 6) {
        std::memcpy(dest, g_bmp_data, count);
    } else {
        std::memset(dest, 0, count);
    }
}
void handleSerialCommand(char *cmd) {
    g_last_serial_cmd = cmd ? cmd : "";
}

static void put_le16(uint8_t *buf, size_t off, uint16_t val) {
    buf[off] = static_cast<uint8_t>(val & 0xFF);
    buf[off + 1] = static_cast<uint8_t>((val >> 8) & 0xFF);
}

static void test_rc_failsafe_is_not_overwritten_by_stale_raw() {
    rcInit();
    for (uint8_t i = 0; i < RC_CHANNELS; i++) {
        eeprom_data.rc_min[i] = 1000;
        eeprom_data.rc_max[i] = 2000;
        eeprom_data.expo[i] = 0.0f;
    }

    // Throttle initializes to safe minimum (1000)
    assert(rc.channels[2] == 1000);

    // Simulate active flight at 80% throttle (1800 us)
    g_mock_millis = 2000;
    for (uint8_t i = 0; i < RC_CHANNELS; i++) rc.raw[i] = 1500;
    rc.raw[2] = 1800;
    ppm_frame_complete = true;
    rcUpdate();
    assert(rc.valid);
    assert(!fd.failsafe);
    assert(rc.channels[2] == 1800);

    // Simulate RC signal loss beyond RC_TIMEOUT_MS: failsafe throttle (1000) MUST stick!
    g_mock_millis = 2000 + RC_TIMEOUT_MS + 50;
    rcUpdate();
    assert(!rc.valid);
    assert(fd.failsafe);
    assert(rc.channels[2] == 1000);
}

static void test_rc_guards_corrupted_calibration_and_deadband() {
    rcInit();
    g_mock_millis = 5000;
    // Corrupted EEPROM calibration where max_val == min_val (would divide by zero)
    for (uint8_t i = 0; i < RC_CHANNELS; i++) {
        eeprom_data.rc_min[i] = 1500;
        eeprom_data.rc_max[i] = 1500;
        rc.raw[i] = 1600;
    }
    ppm_frame_complete = true;
    rcUpdate();
    assert(rc.channels[2] == 1600);

    // applyDeadband & applyExpo edge guards
    assert(applyDeadband(0.5f, 1.0f) == 0.0f);
    assert(applyDeadband(NAN, 0.05f) == 0.0f);
    assert(applyExpo(NAN, 0.3f) == 0.0f);
    assert(std::fabs(applyExpo(0.5f, 2.0f) - 0.125f) < 1e-4f);
}

static void test_bmp280_bosch_datasheet_reference_values() {
    // Official Bosch BMP280 datasheet Section 3.12 compensation test vector:
    // T_expected = 25.08 C, P_expected = 100653.27 Pa
    std::memset(g_bmp_cal, 0, sizeof(g_bmp_cal));
    put_le16(g_bmp_cal, 0, 27504);
    put_le16(g_bmp_cal, 2, static_cast<uint16_t>(26435));
    put_le16(g_bmp_cal, 4, static_cast<uint16_t>(static_cast<int16_t>(-1000)));
    put_le16(g_bmp_cal, 6, 36477);
    put_le16(g_bmp_cal, 8, static_cast<uint16_t>(static_cast<int16_t>(-10685)));
    put_le16(g_bmp_cal, 10, static_cast<uint16_t>(3024));
    put_le16(g_bmp_cal, 12, static_cast<uint16_t>(2855));
    put_le16(g_bmp_cal, 14, static_cast<uint16_t>(140));
    put_le16(g_bmp_cal, 16, static_cast<uint16_t>(static_cast<int16_t>(-7)));
    put_le16(g_bmp_cal, 18, static_cast<uint16_t>(15500));
    put_le16(g_bmp_cal, 20, static_cast<uint16_t>(static_cast<int16_t>(-14600)));
    put_le16(g_bmp_cal, 22, static_cast<uint16_t>(6000));

    Wire.end_status = 0;
    g_bmp_id = 0x58;
    assert(bmp280Init());

    // adc_T = 519888, adc_P = 415148
    int32_t adc_P = 415148;
    int32_t adc_T = 519888;
    g_bmp_data[0] = static_cast<uint8_t>((adc_P >> 12) & 0xFF);
    g_bmp_data[1] = static_cast<uint8_t>((adc_P >> 4) & 0xFF);
    g_bmp_data[2] = static_cast<uint8_t>((adc_P & 0x0F) << 4);
    g_bmp_data[3] = static_cast<uint8_t>((adc_T >> 12) & 0xFF);
    g_bmp_data[4] = static_cast<uint8_t>((adc_T >> 4) & 0xFF);
    g_bmp_data[5] = static_cast<uint8_t>((adc_T & 0x0F) << 4);

    bmp_sea_level_pressure = 101325.0f;
    bmp280Read();

    // Previously bmp_temperature was ~501.6 C (20x wrong)!
    assert(std::fabs(bmp_temperature - 25.08f) < 0.05f);
    assert(std::fabs(bmp_pressure - 100653.27f) < 5.0f);
    assert(std::isfinite(bmp_altitude) && bmp_altitude > 40.0f && bmp_altitude < 70.0f);
}

static void test_wifi_web_ui_js_syntax_and_handlers() {
    // Verify WEB_PAGE no longer has `.catch(e{})` syntax error or `innerHTML+=` XSS
    handleRoot();
    assert(server.last_status == 200);
    assert(server.last_body.s.find(".catch(e{})") == std::string::npos);
    assert(server.last_body.s.find("innerHTML+=") == std::string::npos);
    assert(server.last_body.s.find("encodeURIComponent(c)") != std::string::npos);

    // handleCmd rejects oversized commands (>= 128 chars) and forwards valid ones safely
    server.args.clear();
    server.args["c"] = std::string(140, 'A');
    handleCmd();
    assert(server.last_status == 400);

    server.args["c"] = "STATUS";
    handleCmd();
    assert(server.last_status == 200);
    assert(g_last_serial_cmd == "STATUS");

    // handleSet rejects non-numeric, NaN, negative, and out-of-range PID values
    pid_rate_roll.kp = 1.0f;
    server.args.clear();
    server.args["pid"] = "rate_roll";
    server.args["val"] = "NaN";
    handleSet();
    assert(server.last_status == 400);
    assert(std::fabs(pid_rate_roll.kp - 1.0f) < 1e-4f);

    server.args["val"] = "-2.5";
    handleSet();
    assert(server.last_status == 400);

    server.args["val"] = "1.5abc";
    handleSet();
    assert(server.last_status == 400);

    server.args["val"] = "2.25";
    handleSet();
    assert(server.last_status == 200);
    assert(std::fabs(pid_rate_roll.kp - 2.25f) < 1e-4f);
}

int main() {
    test_rc_failsafe_is_not_overwritten_by_stale_raw();
    test_rc_guards_corrupted_calibration_and_deadband();
    test_bmp280_bosch_datasheet_reference_values();
    test_wifi_web_ui_js_syntax_and_handlers();
    std::printf("ALL 4 RC, BMP280 & WIFI_AP TESTS PASSED\n");
    return 0;
}
