/*
 * Host-side C++ unit tests for core flight controller math & safety paths.
 *
 * Build & run:
 *   g++ -std=c++17 -Wall -Wextra -Werror -Itests -Iesp8266_flight_controller \
 *       tests/test_flight_core.cpp \
 *       esp8266_flight_controller/pid.cpp \
 *       esp8266_flight_controller/madgwick.cpp \
 *       esp8266_flight_controller/motors.cpp \
 *       esp8266_flight_controller/flight_modes.cpp \
 *       -lm -o /tmp/test_flight_core && /tmp/test_flight_core
 */

#include <cassert>
#include <cmath>
#include <cstdio>

#include "config.h"
#include "types.h"
#include "globals.h"
#include "pid.h"
#include "madgwick.h"
#include "motors.h"
#include "flight_modes.h"

// Define globals referenced by firmware modules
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

static bool near(float a, float b, float eps = 1e-2f) {
    return std::fabs(a - b) <= eps;
}

static void test_motor_mix_throttle_expo_does_not_blow_up() {
    motorInit();
    motors.armed = true;
    eeprom_data.throttle_expo = 0.3f;

    // Zero throttle (1000 us) with armed drone should stay at MOTOR_IDLEPWM (1100), never 2000!
    motorMix(1000.0f, 0.0f, 0.0f, 0.0f);
    assert(motors.m1 == MOTOR_IDLEPWM);
    assert(motors.m2 == MOTOR_IDLEPWM);
    assert(motors.m3 == MOTOR_IDLEPWM);
    assert(motors.m4 == MOTOR_IDLEPWM);

    // Mid throttle (1500 us) with 0.3 expo: u=0.5 -> 0.5*0.7 + 0.125*0.3 = 0.3875 -> 1387 us
    motorMix(1500.0f, 0.0f, 0.0f, 0.0f);
    assert(motors.m1 == 1387);
    assert(motors.m2 == 1387);
    assert(motors.m3 == 1387);
    assert(motors.m4 == 1387);

    // Full throttle (2000 us) should reach MOTOR_MAXPWM
    motorMix(2000.0f, 0.0f, 0.0f, 0.0f);
    assert(motors.m1 == MOTOR_MAXPWM);

    // Disarmed drone must always cut motors to MOTOR_MINPWM regardless of throttle
    motors.armed = false;
    motorMix(1800.0f, 100.0f, -50.0f, 25.0f);
    assert(motors.m1 == MOTOR_MINPWM);
    assert(motors.m2 == MOTOR_MINPWM);
    assert(motors.m3 == MOTOR_MINPWM);
    assert(motors.m4 == MOTOR_MINPWM);
}

static void test_motor_mix_nan_safety() {
    motorInit();
    motors.armed = true;
    eeprom_data.throttle_expo = 0.3f;
    motorMix(NAN, INFINITY, -INFINITY, NAN);
    assert(motors.m1 == MOTOR_IDLEPWM);
    assert(motors.m2 == MOTOR_IDLEPWM);
}

static void test_pid_anti_windup_and_nan_guard() {
    PIDController pid{};
    pidInit(&pid, 2.0f, 1.0f, 0.1f, 10.0f, 0.8f, 100.0f);

    float out = pidUpdate(&pid, 5.0f, 0.01f);
    assert(!std::isnan(out));
    assert(out > 0.0f);

    // NaN error or zero/negative dt must not corrupt state
    float prev_out = pid.output;
    float prev_int = pid.integrator;
    assert(near(pidUpdate(&pid, NAN, 0.01f), prev_out));
    assert(near(pidUpdate(&pid, 10.0f, 0.0f), prev_out));
    assert(near(pid.integrator, prev_int));

    // Integrator clamp verification
    for (int i = 0; i < 500; ++i) {
        pidUpdate(&pid, 50.0f, 0.1f);
    }
    assert(near(pid.integrator, 10.0f));
    assert(near(pid.output, 100.0f));

    pidReset(&pid);
    assert(pid.integrator == 0.0f && pid.output == 0.0f);
}

static void test_madgwick_zero_mag_6dof_fallback_and_inv_sqrt() {
    assert(invSqrt(0.0f) == 0.0f);
    assert(invSqrt(-4.0f) == 0.0f);
    assert(invSqrt(NAN) == 0.0f);
    assert(near(invSqrt(4.0f), 0.5f, 1e-4f));

    Quaternion q{};
    quaternionInit(&q);
    Vector3f accel{0.0f, 0.0f, 1.0f};
    Vector3f gyro{0.0f, 0.0f, 0.0f};
    Vector3f zero_mag{0.0f, 0.0f, 0.0f};

    for (int i = 0; i < 200; ++i) {
        madgwickUpdate(&q, &accel, &gyro, &zero_mag, 0.002f);
    }
    assert(!std::isnan(q.w) && !std::isnan(q.x) && !std::isnan(q.y) && !std::isnan(q.z));
    float norm = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
    assert(near(norm, 1.0f, 1e-3f));

    float roll = 0.0f, pitch = 0.0f, yaw = 0.0f;
    quaternionToEuler(&q, &roll, &pitch, &yaw);
    assert(near(roll, 0.0f, 1e-2f));
    assert(near(pitch, 0.0f, 1e-2f));
}

static void test_flight_mode_out_of_bounds_channel_guard() {
    rc.channels[4] = 1500;
    eeprom_data.mode_channel = 255;  // Corrupted EEPROM channel index
    flightModeUpdate();
    assert(fd.flight_mode == MODE_ACRO);
}

int main() {
    test_motor_mix_throttle_expo_does_not_blow_up();
    test_motor_mix_nan_safety();
    test_pid_anti_windup_and_nan_guard();
    test_madgwick_zero_mag_6dof_fallback_and_inv_sqrt();
    test_flight_mode_out_of_bounds_channel_guard();
    std::printf("[PASS] All 5 flight controller core C++ unit test suites passed.\n");
    return 0;
}
