#include "eeprom_params.h"
#include "config.h"
#include "globals.h"
#include "pid.h"
#include <EEPROM.h>
#include <math.h>

static void sanitizePid(PIDController& pid, float kp, float ki, float kd,
                        float i_limit, float d_filter, float output_limit) {
    if (!isfinite(pid.kp) || pid.kp < 0.0f || pid.kp > 100.0f) pid.kp = kp;
    if (!isfinite(pid.ki) || pid.ki < 0.0f || pid.ki > 100.0f) pid.ki = ki;
    if (!isfinite(pid.kd) || pid.kd < 0.0f || pid.kd > 100.0f) pid.kd = kd;
    if (!isfinite(pid.i_limit) || pid.i_limit < 0.0f || pid.i_limit > 1000.0f) pid.i_limit = i_limit;
    if (!isfinite(pid.d_filter) || pid.d_filter < 0.0f || pid.d_filter > 1.0f) pid.d_filter = d_filter;
    if (!isfinite(pid.output_limit) || pid.output_limit <= 0.0f || pid.output_limit > 2000.0f) pid.output_limit = output_limit;
    pid.integrator = 0.0f;
    pid.prev_error = 0.0f;
    pid.d_filtered = 0.0f;
    pid.output = 0.0f;
}

static void sanitizeVectorOffset(Vector3f& v) {
    if (!isfinite(v.x)) v.x = 0.0f;
    if (!isfinite(v.y)) v.y = 0.0f;
    if (!isfinite(v.z)) v.z = 0.0f;
}

static void sanitizeVectorScale(Vector3f& v) {
    if (!isfinite(v.x) || v.x <= 0.0f) v.x = 1.0f;
    if (!isfinite(v.y) || v.y <= 0.0f) v.y = 1.0f;
    if (!isfinite(v.z) || v.z <= 0.0f) v.z = 1.0f;
}

static void sanitizeEepromData() {
    sanitizePid(eeprom_data.pid_rate_roll, 1.0f, 0.0f, 0.01f, 50.0f, 0.8f, 500.0f);
    sanitizePid(eeprom_data.pid_rate_pitch, 1.0f, 0.0f, 0.01f, 50.0f, 0.8f, 500.0f);
    sanitizePid(eeprom_data.pid_rate_yaw, 1.5f, 0.0f, 0.0f, 50.0f, 0.8f, 500.0f);
    sanitizePid(eeprom_data.pid_angle_roll, 2.0f, 0.0f, 0.0f, 20.0f, 0.8f, 200.0f);
    sanitizePid(eeprom_data.pid_angle_pitch, 2.0f, 0.0f, 0.0f, 20.0f, 0.8f, 200.0f);

    sanitizeVectorOffset(eeprom_data.accel_offset);
    sanitizeVectorScale(eeprom_data.accel_scale);
    sanitizeVectorOffset(eeprom_data.gyro_offset);
    sanitizeVectorOffset(eeprom_data.mag_offset);
    sanitizeVectorScale(eeprom_data.mag_scale);

    for (uint8_t i = 0; i < RC_CHANNELS; i++) {
        if (eeprom_data.rc_min[i] < 800 || eeprom_data.rc_min[i] > 2200 ||
            eeprom_data.rc_max[i] < 800 || eeprom_data.rc_max[i] > 2200 ||
            eeprom_data.rc_min[i] >= eeprom_data.rc_max[i]) {
            eeprom_data.rc_min[i] = 1000;
            eeprom_data.rc_max[i] = 2000;
            eeprom_data.rc_mid[i] = 1500;
        } else if (eeprom_data.rc_mid[i] < eeprom_data.rc_min[i] ||
                   eeprom_data.rc_mid[i] > eeprom_data.rc_max[i]) {
            eeprom_data.rc_mid[i] = (uint16_t)((eeprom_data.rc_min[i] + eeprom_data.rc_max[i]) / 2);
        }

        if (!isfinite(eeprom_data.expo[i]) || eeprom_data.expo[i] < 0.0f || eeprom_data.expo[i] > 1.0f) {
            eeprom_data.expo[i] = 0.0f;
        }

        if (eeprom_data.failsafe_values[i] < MOTOR_MINPWM || eeprom_data.failsafe_values[i] > MOTOR_MAXPWM) {
            eeprom_data.failsafe_values[i] = (i == 2 || i == 4) ? 1000 : 1500;
        }
    }

    if (!isfinite(eeprom_data.throttle_expo) || eeprom_data.throttle_expo < 0.0f || eeprom_data.throttle_expo > 1.0f) {
        eeprom_data.throttle_expo = 0.3f;
    }
    if (eeprom_data.mode_channel >= RC_CHANNELS) {
        eeprom_data.mode_channel = 4;
    }
    if (!isfinite(eeprom_data.max_altitude) || eeprom_data.max_altitude < 0.0f) {
        eeprom_data.max_altitude = 50.0f;
    }
    if (!isfinite(eeprom_data.max_distance) || eeprom_data.max_distance < 0.0f) {
        eeprom_data.max_distance = 0.0f;
    }
    if (!isfinite(eeprom_data.bat_voltage_min) || eeprom_data.bat_voltage_min <= 0.0f) {
        eeprom_data.bat_voltage_min = (float)BATTERY_VOLTAGE_MIN;
    }
    if (eeprom_data.failsafe_action > FAILSAFE_RTL) {
        eeprom_data.failsafe_action = FAILSAFE_HOLD;
    }
    if (!isfinite(eeprom_data.geofence_radius) || eeprom_data.geofence_radius < 0.0f) {
        eeprom_data.geofence_radius = 100.0f;
    }
}

void eepromLoadDefaults() {
    eeprom_data.magic = EEPROM_MAGIC_VALUE;
    pidInit(&eeprom_data.pid_rate_roll, 1.0f, 0.0f, 0.01f, 50.0f, 0.8f, 500.0f);
    pidInit(&eeprom_data.pid_rate_pitch, 1.0f, 0.0f, 0.01f, 50.0f, 0.8f, 500.0f);
    pidInit(&eeprom_data.pid_rate_yaw, 1.5f, 0.0f, 0.0f, 50.0f, 0.8f, 500.0f);
    pidInit(&eeprom_data.pid_angle_roll, 2.0f, 0.0f, 0.0f, 20.0f, 0.8f, 200.0f);
    pidInit(&eeprom_data.pid_angle_pitch, 2.0f, 0.0f, 0.0f, 20.0f, 0.8f, 200.0f);
    eeprom_data.accel_offset = {0, 0, 0};
    eeprom_data.accel_scale = {1, 1, 1};
    eeprom_data.gyro_offset = {0, 0, 0};
    eeprom_data.mag_offset = {0, 0, 0};
    eeprom_data.mag_scale = {1, 1, 1};
    for (uint8_t i = 0; i < RC_CHANNELS; i++) {
        eeprom_data.rc_min[i] = 1000;
        eeprom_data.rc_max[i] = 2000;
        eeprom_data.rc_mid[i] = 1500;
        eeprom_data.expo[i] = 0.0f;
        eeprom_data.failsafe_values[i] = (i == 2 || i == 4) ? 1000 : 1500;
    }
    eeprom_data.max_altitude = 50.0f;
    eeprom_data.max_distance = 0.0f;
    eeprom_data.bat_voltage_min = 3.3f;
    eeprom_data.throttle_expo = 0.3f;
    eeprom_data.mode_channel = 4;
    eeprom_data.battery_capacity_mah = 2200;
    eeprom_data.failsafe_action = FAILSAFE_HOLD;
    eeprom_data.geofence_radius = 100.0f;
}

void eepromSave() {
    EEPROM.put(EEPROM_DATA_ADDR, eeprom_data);
    EEPROM.commit();
}

void eepromLoad() {
    EEPROM.get(EEPROM_DATA_ADDR, eeprom_data);
    if (eeprom_data.magic != EEPROM_MAGIC_VALUE) {
        Serial.println("[EEPROM] Invalid magic, loading defaults");
        eepromLoadDefaults();
        eepromSave();
    } else {
        Serial.println("[EEPROM] Loaded valid data");
        sanitizeEepromData();
    }
    pid_rate_roll = eeprom_data.pid_rate_roll;
    pid_rate_pitch = eeprom_data.pid_rate_pitch;
    pid_rate_yaw = eeprom_data.pid_rate_yaw;
    pid_angle_roll = eeprom_data.pid_angle_roll;
    pid_angle_pitch = eeprom_data.pid_angle_pitch;
}
