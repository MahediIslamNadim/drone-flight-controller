#include "pid.h"
#include <math.h>

static float clampFloat(float value, float low, float high) {
    if (value < low) return low;
    if (value > high) return high;
    return value;
}

void pidInit(PIDController *pid, float kp, float ki, float kd, float i_limit, float d_filter, float output_limit) {
    if (!pid) return;
    pid->kp = kp;
    pid->ki = ki;
    pid->kd = kd;
    pid->i_limit = (i_limit >= 0.0f) ? i_limit : -i_limit;
    pid->d_filter = clampFloat(d_filter, 0.0f, 1.0f);
    pid->output_limit = (output_limit >= 0.0f) ? output_limit : -output_limit;
    pid->integrator = 0.0f;
    pid->prev_error = 0.0f;
    pid->d_filtered = 0.0f;
    pid->output = 0.0f;
}

float pidUpdate(PIDController *pid, float error, float dt) {
    if (!pid) return 0.0f;
    if (dt <= 0.0f || isnan(dt) || isinf(dt) || isnan(error) || isinf(error)) {
        return pid->output;
    }
    float p_term = pid->kp * error;
    pid->integrator = clampFloat(pid->integrator + error * dt, -pid->i_limit, pid->i_limit);
    float i_term = pid->ki * pid->integrator;
    float d_raw = (error - pid->prev_error) / dt;
    float alpha = clampFloat(pid->d_filter, 0.0f, 1.0f);
    pid->d_filtered = pid->d_filtered * alpha + d_raw * (1.0f - alpha);
    float d_term = pid->kd * pid->d_filtered;
    pid->prev_error = error;
    pid->output = clampFloat(p_term + i_term + d_term, -pid->output_limit, pid->output_limit);
    return pid->output;
}

void pidReset(PIDController *pid) {
    if (!pid) return;
    pid->integrator = 0.0f;
    pid->prev_error = 0.0f;
    pid->d_filtered = 0.0f;
    pid->output = 0.0f;
}
