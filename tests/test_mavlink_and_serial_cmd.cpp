/*
 * Host C++17 unit tests for MAVLink framing & serial command safety.
 *
 * Build & run with sanitizers:
 *   g++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined \
 *       -Itests/stubs_cmd -Iesp8266_flight_controller \
 *       tests/test_mavlink_and_serial_cmd.cpp \
 *       esp8266_flight_controller/mavlink_send.cpp \
 *       esp8266_flight_controller/serial_cmd.cpp \
 *       -lm -o /tmp/test_mavlink_and_serial_cmd && /tmp/test_mavlink_and_serial_cmd
 */

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "Arduino.h"
#include "config.h"
#include "types.h"
#include "globals.h"
#include "mavlink_send.h"
#include "serial_cmd.h"

// Mock globals & firmware stubs
unsigned long g_mock_millis = 1000;
MockSerial Serial;
MockWire Wire;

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

// Minimal stubs for external firmware functions referenced by serial_cmd.cpp
void mpu6050ReadAccel(Vector3f *v) { if (v) *v = {0, 0, 1}; }
void mpu6050ReadGyro(Vector3f *v) { if (v) *v = {0, 0, 0}; }
void motorWriteAll(uint16_t m1, uint16_t m2, uint16_t m3, uint16_t m4) {
    motors.m1 = m1; motors.m2 = m2; motors.m3 = m3; motors.m4 = m4;
}
void rcUpdate() {}
void eepromLoadDefaults() {}
void eepromSave() {}
void eepromLoad() {}

static void test_servo_output_frame_no_overflow_and_valid_length() {
    Serial.tx.clear();
    motors.m1 = 1150;
    motors.m2 = 1250;
    motors.m3 = 1350;
    motors.m4 = 1450;

    sendServoOutput();

    // Header (6) + Payload (17) + Checksum (1) = 24 bytes
    assert(Serial.tx.size() == 24);
    assert(Serial.tx[0] == 0xFE);
    assert(Serial.tx[1] == 17);
    assert(Serial.tx[5] == MAVLINK_MSG_ID_SERVO_OUTPUT_RAW);

    uint16_t m1 = 0, m4 = 0;
    std::memcpy(&m1, &Serial.tx[7], 2);
    std::memcpy(&m4, &Serial.tx[13], 2);
    assert(m1 == 1150);
    assert(m4 == 1450);

    uint8_t expected_crc = mavChecksum(&Serial.tx[6], 17);
    assert(Serial.tx[23] == expected_crc);
    assert(mavChecksum(nullptr, 5) == 0);
}

static void test_heartbeat_encodes_armed_and_mode() {
    Serial.tx.clear();
    motors.armed = true;
    fd.flight_mode = MODE_ALTHOLD;

    sendHeartbeat();

    assert(Serial.tx.size() == 6 + 9 + 1);
    assert(Serial.tx[5] == MAVLINK_MSG_ID_HEARTBEAT);
    assert((Serial.tx[6 + 2] & 0x80) != 0); // armed bit in base_mode
    uint32_t custom_mode = 0;
    std::memcpy(&custom_mode, &Serial.tx[6 + 3], 4);
    assert(custom_mode == MODE_ALTHOLD);
}

static void test_set_pid_parses_all_four_args_and_guards_overflow() {
    pid_rate_roll = {};
    char valid_cmd[] = "SET_PID rate_roll 1.25 0.15 0.025";
    handleSerialCommand(valid_cmd);
    assert(std::fabs(pid_rate_roll.kp - 1.25f) < 1e-4f);
    assert(std::fabs(pid_rate_roll.ki - 0.15f) < 1e-4f);
    assert(std::fabs(pid_rate_roll.kd - 0.025f) < 1e-4f);

    // Oversized target token must not overflow stack (verified under ASan)
    char long_cmd[] = "SET_PID AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA 2.0 1.0 0.5";
    handleSerialCommand(long_cmd);
    assert(std::fabs(pid_rate_roll.kp - 1.25f) < 1e-4f);
}

static void test_bare_commands_do_not_read_past_null() {
    // Previously cmd + 6 / cmd + 8 / cmd + 10 read past the NUL terminator
    char c1[] = "MOTOR";
    char c2[] = "SET_PID";
    char c3[] = "LOG";
    char c4[] = "BETA";
    char c5[] = "PARAM_SET";
    char c6[] = "PARAM_GET";
    handleSerialCommand(c1);
    handleSerialCommand(c2);
    handleSerialCommand(c3);
    handleSerialCommand(c4);
    handleSerialCommand(c5);
    handleSerialCommand(c6);
}

static void test_param_set_bounds_and_motor_timeout_disarms() {
    eeprom_data.mode_channel = 4;
    char bad_ch[] = "PARAM_SET MODE_CHANNEL 99";
    handleSerialCommand(bad_ch);
    assert(eeprom_data.mode_channel == 4); // rejected out-of-range channel

    char bad_expo[] = "PARAM_SET THROTTLE_EXPO 5.0";
    handleSerialCommand(bad_expo);
    assert(std::fabs(eeprom_data.throttle_expo - 1.0f) < 1e-4f);

    // Start motor test and advance clock past timeout -> must disarm
    rc.channels[2] = 1000;
    g_mock_millis = 1000;
    char motor_cmd[] = "MOTOR 1200 1200 1200 1200";
    handleSerialCommand(motor_cmd);
    assert(motors.test_mode && motors.armed);

    g_mock_millis = 7000;
    handleSerial();
    assert(!motors.test_mode && !motors.armed && !fd.armed);
    assert(motors.m1 == MOTOR_MINPWM);
}

int main() {
    test_servo_output_frame_no_overflow_and_valid_length();
    test_heartbeat_encodes_armed_and_mode();
    test_set_pid_parses_all_four_args_and_guards_overflow();
    test_bare_commands_do_not_read_past_null();
    test_param_set_bounds_and_motor_timeout_disarms();
    std::printf("ALL 5 MAVLINK & SERIAL_CMD TESTS PASSED\n");
    return 0;
}
