#include "binary_log.h"
#include "config.h"
#include "globals.h"
#include <Arduino.h>
#include <math.h>
#include <string.h>

static int16_t clampToInt16(float value) {
    if (!isfinite(value)) return 0;
    if (value >= 32767.0f) return 32767;
    if (value <= -32768.0f) return -32768;
    return (int16_t)lroundf(value);
}

static float sanitizeFloat(float value) {
    return isfinite(value) ? value : 0.0f;
}

template <typename T>
static void appendLE(uint8_t* buf, size_t& offset, const T& val) {
    memcpy(buf + offset, &val, sizeof(T));
    offset += sizeof(T);
}

void binaryLogWrite() {
    if (!log_enable) return;

    uint8_t frame[65];
    size_t offset = 0;

    frame[offset++] = 0xA3;
    frame[offset++] = 0x95;

    uint32_t ts = (uint32_t)millis();
    appendLE(frame, offset, ts);

    appendLE(frame, offset, clampToInt16(fd.accel.x * 1000.0f));
    appendLE(frame, offset, clampToInt16(fd.accel.y * 1000.0f));
    appendLE(frame, offset, clampToInt16(fd.accel.z * 1000.0f));
    appendLE(frame, offset, clampToInt16(fd.gyro.x * 1000.0f));
    appendLE(frame, offset, clampToInt16(fd.gyro.y * 1000.0f));
    appendLE(frame, offset, clampToInt16(fd.gyro.z * 1000.0f));
    appendLE(frame, offset, clampToInt16(fd.mag.x * 1000.0f));
    appendLE(frame, offset, clampToInt16(fd.mag.y * 1000.0f));
    appendLE(frame, offset, clampToInt16(fd.mag.z * 1000.0f));

    appendLE(frame, offset, sanitizeFloat(fd.roll));
    appendLE(frame, offset, sanitizeFloat(fd.pitch));
    appendLE(frame, offset, sanitizeFloat(fd.yaw));

    for (uint8_t i = 0; i < 8; i++) {
        uint16_t ch = (i < RC_CHANNELS) ? rc.channels[i] : 0;
        appendLE(frame, offset, ch);
    }

    uint16_t m[4] = {motors.m1, motors.m2, motors.m3, motors.m4};
    for (uint8_t i = 0; i < 4; i++) {
        appendLE(frame, offset, m[i]);
    }

    appendLE(frame, offset, clampToInt16(fd.battery_voltage * 100.0f));
    appendLE(frame, offset, clampToInt16(fd.battery_current * 100.0f));

    uint8_t checksum = 0;
    for (size_t i = 0; i < offset; i++) {
        checksum ^= frame[i];
    }
    frame[offset++] = checksum;

    Serial.write(frame, offset);
}
