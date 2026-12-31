#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>

#include "battery.h"
#include "binary_log.h"
#include "config.h"
#include "eeprom_params.h"
#include "globals.h"

// Define globals referenced by battery.cpp, binary_log.cpp, and eeprom_params.cpp
ESP8266WebServer server(80);
FlightData fd{};
EEPROMData eeprom_data{};
PIDController pid_rate_roll{}, pid_rate_pitch{}, pid_rate_yaw{};
PIDController pid_angle_roll{}, pid_angle_pitch{};
RCData rc{};
MotorOutput motors{};
bool log_enable = false;

static int tests_passed = 0;

static void check(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        std::exit(1);
    }
    tests_passed++;
}

static void testBatteryClampingAndAveraging() {
    fd = FlightData{};

    // Negative ADC readings must clamp to 0 (no uint32_t underflow)
    g_mock_analog_value = -500;
    for (int i = 0; i < 16; i++) {
        batteryUpdate();
    }
    check(std::fabs(fd.battery_voltage - 0.0f) < 1e-4f, "negative ADC clamps to 0V");
    check(fd.battery_percent == 0, "0V maps to 0%");

    // Over-range ADC readings must clamp to 1023
    g_mock_analog_value = 4095;
    for (int i = 0; i < 16; i++) {
        batteryUpdate();
    }
    check(std::fabs(fd.battery_voltage - 13.2f) < 1e-3f, "over-range ADC clamps to 1023 (13.2V)");
    check(fd.battery_percent == 100, "over-max voltage clamps to 100%");

    // Mid-range 1S voltage (~3.75V -> ADC ~291) should produce ~50%
    g_mock_analog_value = 291;
    for (int i = 0; i < 16; i++) {
        batteryUpdate();
    }
    check(fd.battery_voltage > 3.7f && fd.battery_voltage < 3.8f, "mid-range ADC voltage accuracy");
    check(fd.battery_percent >= 48 && fd.battery_percent <= 52, "mid-range battery percent around 50%");
}

static void testBinaryLogDisabledNoOutput() {
    Serial.clear();
    log_enable = false;
    binaryLogWrite();
    check(Serial.tx_bytes.empty(), "binaryLogWrite emits nothing when disabled");
}

static void testBinaryLogFullFrameChecksumAndClamping() {
    Serial.clear();
    log_enable = true;
    g_mock_millis = 0x12345678UL;

    fd = FlightData{};
    fd.accel = {1.5f, std::numeric_limits<float>::quiet_NaN(), 1000.0f};
    fd.gyro = {-1000.0f, std::numeric_limits<float>::infinity(), -0.25f};
    fd.mag = {0.5f, -0.5f, -std::numeric_limits<float>::infinity()};
    fd.roll = 12.5f;
    fd.pitch = std::numeric_limits<float>::quiet_NaN();
    fd.yaw = -45.0f;
    fd.battery_voltage = 11.45f;
    fd.battery_current = 500.0f; // 50000 -> clamps to 32767

    for (uint8_t i = 0; i < RC_CHANNELS; i++) {
        rc.channels[i] = static_cast<uint16_t>(1100 + i * 100);
    }
    motors.m1 = 1200;
    motors.m2 = 1300;
    motors.m3 = 1400;
    motors.m4 = 1500;

    binaryLogWrite();

    check(Serial.tx_bytes.size() == 65, "binary log frame is exactly 65 bytes");
    check(Serial.tx_bytes[0] == 0xA3 && Serial.tx_bytes[1] == 0x95, "sync header bytes match");

    // Verify full-frame XOR checksum across all 64 preceding bytes
    uint8_t expected_xor = 0;
    for (size_t i = 0; i < 64; i++) {
        expected_xor ^= Serial.tx_bytes[i];
    }
    check(Serial.tx_bytes[64] == expected_xor, "checksum covers entire 64-byte frame");

    // Verify timestamp
    uint32_t ts = 0;
    std::memcpy(&ts, Serial.tx_bytes.data() + 2, sizeof(ts));
    check(ts == 0x12345678UL, "timestamp encoded accurately");

    // Verify clamped int16 IMU fields
    int16_t ax = 0, ay = 0, az = 0, gx = 0, gy = 0;
    std::memcpy(&ax, Serial.tx_bytes.data() + 6, 2);
    std::memcpy(&ay, Serial.tx_bytes.data() + 8, 2);
    std::memcpy(&az, Serial.tx_bytes.data() + 10, 2);
    std::memcpy(&gx, Serial.tx_bytes.data() + 12, 2);
    std::memcpy(&gy, Serial.tx_bytes.data() + 14, 2);
    check(ax == 1500, "accel.x scaled properly");
    check(ay == 0, "NaN accel.y sanitized to 0");
    check(az == 32767, "overflow accel.z clamped to 32767");
    check(gx == -32768, "underflow gyro.x clamped to -32768");
    check(gy == 0, "Inf gyro.y sanitized to 0");

    // Verify sanitized Euler pitch (NaN -> 0.0f)
    float pitch = -1.0f;
    std::memcpy(&pitch, Serial.tx_bytes.data() + 28, sizeof(pitch));
    check(pitch == 0.0f, "NaN pitch sanitized to 0.0f");

    // Verify battery voltage and clamped battery current
    int16_t bv = 0, bc = 0;
    std::memcpy(&bv, Serial.tx_bytes.data() + 60, 2);
    std::memcpy(&bc, Serial.tx_bytes.data() + 62, 2);
    check(bv == 1145, "battery voltage scaled to centivolts");
    check(bc == 32767, "overflow battery current clamped to 32767");
}

static void testEepromDefaultsAndInvalidMagic() {
    EEPROM.reset(0xFF);
    Serial.clear();

    // Poison eeprom_data before load to confirm failsafe_values get initialized
    std::memset(&eeprom_data, 0, sizeof(eeprom_data));
    eepromLoad();

    check(eeprom_data.magic == EEPROM_MAGIC_VALUE, "invalid magic loads defaults");
    check(EEPROM.commit_count == 1, "defaults saved to EEPROM on invalid magic");
    check(eeprom_data.failsafe_values[0] == 1500, "roll failsafe default is 1500");
    check(eeprom_data.failsafe_values[1] == 1500, "pitch failsafe default is 1500");
    check(eeprom_data.failsafe_values[2] == 1000, "throttle failsafe default is 1000");
    check(eeprom_data.failsafe_values[3] == 1500, "yaw failsafe default is 1500");
    check(eeprom_data.failsafe_values[4] == 1000, "mode channel failsafe default is 1000");
    check(eeprom_data.mode_channel == 4, "default mode channel is 4");
    check(pid_rate_roll.kp == 1.0f, "live PID synced from loaded defaults");
}

static void testEepromSanitizesCorruptedValidMagic() {
    EEPROM.reset(0x00);
    Serial.clear();

    EEPROMData corrupt{};
    corrupt.magic = EEPROM_MAGIC_VALUE;
    corrupt.pid_rate_roll.kp = std::numeric_limits<float>::quiet_NaN();
    corrupt.pid_rate_roll.ki = -5.0f;
    corrupt.pid_rate_roll.kd = 250.0f;
    corrupt.pid_rate_roll.i_limit = -1.0f;
    corrupt.pid_rate_roll.d_filter = 5.0f;
    corrupt.pid_rate_roll.output_limit = 0.0f;
    corrupt.pid_rate_roll.integrator = 999.0f;

    corrupt.accel_offset = {std::numeric_limits<float>::quiet_NaN(), 0.1f, 0.2f};
    corrupt.accel_scale = {0.0f, -2.0f, 1.05f};
    corrupt.rc_min[0] = 2000;
    corrupt.rc_max[0] = 1000; // inverted
    corrupt.rc_mid[0] = 500;
    corrupt.expo[0] = 3.5f;
    corrupt.failsafe_values[2] = 0; // out of [1000, 2000]
    corrupt.throttle_expo = std::numeric_limits<float>::infinity();
    corrupt.mode_channel = 99; // out of bounds
    corrupt.max_altitude = -10.0f;
    corrupt.bat_voltage_min = -1.0f;
    corrupt.failsafe_action = 42;
    corrupt.geofence_radius = std::numeric_limits<float>::quiet_NaN();

    EEPROM.put(EEPROM_DATA_ADDR, corrupt);
    eepromLoad();

    check(std::isfinite(pid_rate_roll.kp) && pid_rate_roll.kp == 1.0f, "NaN PID kp repaired");
    check(pid_rate_roll.ki == 0.0f, "negative PID ki repaired");
    check(pid_rate_roll.kd == 0.01f, "excessive PID kd repaired");
    check(pid_rate_roll.d_filter == 0.8f, "out-of-range d_filter repaired");
    check(pid_rate_roll.output_limit == 500.0f, "zero output_limit repaired");
    check(pid_rate_roll.integrator == 0.0f, "stale PID integrator cleared on load");

    check(eeprom_data.accel_offset.x == 0.0f, "NaN accel_offset.x repaired");
    check(eeprom_data.accel_scale.x == 1.0f && eeprom_data.accel_scale.y == 1.0f, "non-positive accel_scale repaired");
    check(eeprom_data.accel_scale.z == 1.05f, "valid accel_scale.z preserved");

    check(eeprom_data.rc_min[0] == 1000 && eeprom_data.rc_max[0] == 2000 && eeprom_data.rc_mid[0] == 1500,
          "inverted RC min/max repaired");
    check(eeprom_data.expo[0] == 0.0f, "out-of-range RC expo repaired");
    check(eeprom_data.failsafe_values[2] == 1000, "zero throttle failsafe repaired to 1000");

    check(eeprom_data.throttle_expo == 0.3f, "Inf throttle_expo repaired");
    check(eeprom_data.mode_channel == 4, "out-of-bounds mode_channel repaired");
    check(eeprom_data.max_altitude == 50.0f, "negative max_altitude repaired");
    check(std::fabs(eeprom_data.bat_voltage_min - 3.3f) < 1e-4f, "negative bat_voltage_min repaired");
    check(eeprom_data.failsafe_action == FAILSAFE_HOLD, "invalid failsafe_action repaired");
    check(eeprom_data.geofence_radius == 100.0f, "NaN geofence_radius repaired");
}

int main() {
    testBatteryClampingAndAveraging();
    testBinaryLogDisabledNoOutput();
    testBinaryLogFullFrameChecksumAndClamping();
    testEepromDefaultsAndInvalidMagic();
    testEepromSanitizesCorruptedValidMagic();
    std::cout << "ALL TESTS PASSED (" << tests_passed << " assertions)\n";
    return 0;
}
