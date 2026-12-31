#include "battery.h"
#include "config.h"
#include "globals.h"
#include <Arduino.h>
#include <math.h>

void batteryUpdate() {
    static uint32_t bat_sum = 0;
    static uint8_t bat_count = 0;

    int raw = analogRead(PIN_BATTERY);
    if (raw < 0) raw = 0;
    if (raw > 1023) raw = 1023;

    bat_sum += (uint32_t)raw;
    bat_count++;
    if (bat_count >= 16) {
        float avg_adc = (float)bat_sum / (float)bat_count;
        float voltage = (avg_adc / 1023.0f) * 3.3f * 4.0f;
        fd.battery_voltage = isfinite(voltage) ? voltage : 0.0f;

        const float v_min = (float)BATTERY_VOLTAGE_MIN;
        const float v_max = (float)BATTERY_VOLTAGE_MAX;
        if (v_max > v_min) {
            float pct = ((fd.battery_voltage - v_min) / (v_max - v_min)) * 100.0f;
            if (pct < 0.0f) pct = 0.0f;
            if (pct > 100.0f) pct = 100.0f;
            fd.battery_percent = (uint8_t)lroundf(pct);
        } else {
            fd.battery_percent = 0;
        }

        bat_sum = 0;
        bat_count = 0;
    }
}
