#include "madgwick.h"
#include "globals.h"
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846f
#endif

void quaternionInit(Quaternion *q) {
    if (!q) return;
    q->w = 1.0f; q->x = 0.0f; q->y = 0.0f; q->z = 0.0f;
}

void quaternionNormalize(Quaternion *q) {
    if (!q) return;
    float norm_sq = q->w * q->w + q->x * q->x + q->y * q->y + q->z * q->z;
    if (norm_sq > 0.0f && !isnan(norm_sq) && !isinf(norm_sq)) {
        float inv_norm = 1.0f / sqrtf(norm_sq);
        q->w *= inv_norm; q->x *= inv_norm; q->y *= inv_norm; q->z *= inv_norm;
    } else {
        quaternionInit(q);
    }
}

void quaternionToEuler(Quaternion *q, float *roll, float *pitch, float *yaw) {
    if (!q || !roll || !pitch || !yaw) return;
    *roll = atan2f(2.0f * (q->w * q->x + q->y * q->z), 1.0f - 2.0f * (q->x * q->x + q->y * q->y));
    float sinp = 2.0f * (q->w * q->y - q->z * q->x);
    if (fabsf(sinp) >= 1.0f) {
        *pitch = copysignf((float)M_PI / 2.0f, sinp);
    } else {
        *pitch = asinf(sinp);
    }
    *yaw = atan2f(2.0f * (q->w * q->z + q->x * q->y), 1.0f - 2.0f * (q->y * q->y + q->z * q->z));
}

void madgwickUpdate(Quaternion *q, Vector3f *accel, Vector3f *gyro, Vector3f *mag, float dt) {
    if (!q || !accel || !gyro || dt <= 0.0f || isnan(dt) || isinf(dt)) return;

    float ax = accel->x, ay = accel->y, az = accel->z;
    float gx = gyro->x, gy = gyro->y, gz = gyro->z;
    float mx = mag ? mag->x : 0.0f;
    float my = mag ? mag->y : 0.0f;
    float mz = mag ? mag->z : 0.0f;
    float q0 = q->w, q1 = q->x, q2 = q->y, q3 = q->z;
    float recipNorm;
    float s0, s1, s2, s3;
    float qDot1, qDot2, qDot3, qDot4;

    qDot1 = 0.5f * (-q1 * gx - q2 * gy - q3 * gz);
    qDot2 = 0.5f * (q0 * gx + q2 * gz - q3 * gy);
    qDot3 = 0.5f * (q0 * gy - q1 * gz + q3 * gx);
    qDot4 = 0.5f * (q0 * gz + q1 * gy - q2 * gx);

    float accel_norm_sq = ax * ax + ay * ay + az * az;
    float mag_norm_sq = mx * mx + my * my + mz * mz;

    if (accel_norm_sq > 0.0f) {
        recipNorm = invSqrt(accel_norm_sq);
        ax *= recipNorm; ay *= recipNorm; az *= recipNorm;

        float _2q0 = 2.0f * q0;
        float _2q1 = 2.0f * q1;
        float _2q2 = 2.0f * q2;
        float _2q3 = 2.0f * q3;
        float q0q0 = q0 * q0;
        float q1q1 = q1 * q1;
        float q2q2 = q2 * q2;
        float q3q3 = q3 * q3;

        if (mag_norm_sq > 0.0f) {
            recipNorm = invSqrt(mag_norm_sq);
            mx *= recipNorm; my *= recipNorm; mz *= recipNorm;

            float _2q0mx = 2.0f * q0 * mx;
            float _2q0my = 2.0f * q0 * my;
            float _2q0mz = 2.0f * q0 * mz;
            float _2q1mx = 2.0f * q1 * mx;
            float _2q0q2 = 2.0f * q0 * q2;
            float _2q2q3 = 2.0f * q2 * q3;
            float q0q1 = q0 * q1;
            float q0q2 = q0 * q2;
            float q0q3 = q0 * q3;
            float q1q2 = q1 * q2;
            float q1q3 = q1 * q3;
            float q2q3 = q2 * q3;

            float hx = mx * q0q0 - _2q0my * q3 + _2q0mz * q2 + mx * q1q1 + _2q1 * my * q2 + _2q1 * mz * q3 - mx * q2q2 - mx * q3q3;
            float hy = _2q0mx * q3 + my * q0q0 - _2q0mz * q1 + _2q1mx * q2 - my * q1q1 + my * q2q2 + _2q2 * mz * q3 - my * q3q3;
            float _2bx = sqrtf(hx * hx + hy * hy);
            float _2bz = -_2q0mx * q2 + _2q0my * q1 + mz * q0q0 + _2q1mx * q3 - mz * q1q1 + _2q2 * my * q3 - mz * q2q2 + mz * q3q3;
            float _4bx = 2.0f * _2bx;
            float _4bz = 2.0f * _2bz;

            s0 = -_2q2 * (2.0f * q1q3 - _2q0q2 - ax) + _2q1 * (2.0f * q0q1 + _2q2q3 - ay) - _2bz * q2 * (_2bx * (0.5f - q2q2 - q3q3) + _2bz * (q1q3 - q0q2) - mx) + (-_2bx * q3 + _2bz * q1) * (_2bx * (q1q2 - q0q3) + _2bz * (q0q1 + q2q3) - my) + _2bx * q2 * (_2bx * (q0q2 + q1q3) + _2bz * (0.5f - q1q1 - q2q2) - mz);
            s1 = _2q3 * (2.0f * q1q3 - _2q0q2 - ax) + _2q0 * (2.0f * q0q1 + _2q2q3 - ay) - 4.0f * q1 * (1.0f - 2.0f * q1q1 - 2.0f * q2q2 - az) + _2bz * q3 * (_2bx * (0.5f - q2q2 - q3q3) + _2bz * (q1q3 - q0q2) - mx) + (_2bx * q2 + _2bz * q0) * (_2bx * (q1q2 - q0q3) + _2bz * (q0q1 + q2q3) - my) + (_2bx * q3 - _4bz * q1) * (_2bx * (q0q2 + q1q3) + _2bz * (0.5f - q1q1 - q2q2) - mz);
            s2 = -_2q0 * (2.0f * q1q3 - _2q0q2 - ax) + _2q3 * (2.0f * q0q1 + _2q2q3 - ay) - 4.0f * q2 * (1.0f - 2.0f * q1q1 - 2.0f * q2q2 - az) + (-_4bx * q2 - _2bz * q0) * (_2bx * (0.5f - q2q2 - q3q3) + _2bz * (q1q3 - q0q2) - mx) + (_2bx * q1 + _2bz * q3) * (_2bx * (q1q2 - q0q3) + _2bz * (q0q1 + q2q3) - my) + (_2bx * q0 - _4bz * q2) * (_2bx * (q0q2 + q1q3) + _2bz * (0.5f - q1q1 - q2q2) - mz);
            s3 = _2q1 * (2.0f * q1q3 - _2q0q2 - ax) + _2q2 * (2.0f * q0q1 + _2q2q3 - ay) + (-_4bx * q3 + _2bz * q1) * (_2bx * (0.5f - q2q2 - q3q3) + _2bz * (q1q3 - q0q2) - mx) + (-_2bx * q0 + _2bz * q2) * (_2bx * (q1q2 - q0q3) + _2bz * (q0q1 + q2q3) - my) + _2bx * q1 * (_2bx * (q0q2 + q1q3) + _2bz * (0.5f - q1q1 - q2q2) - mz);
        } else {
            // 6-DOF IMU fallback when magnetometer reading is absent/zero
            float _4q0 = 4.0f * q0;
            float _4q1 = 4.0f * q1;
            float _4q2 = 4.0f * q2;
            float _8q1 = 8.0f * q1;
            float _8q2 = 8.0f * q2;

            s0 = _4q0 * q2q2 + _2q2 * ax + _4q0 * q1q1 - _2q1 * ay;
            s1 = _4q1 * q3q3 - _2q3 * ax + 4.0f * q0q0 * q1 - _2q0 * ay - _4q1 + _8q1 * q1q1 + _8q1 * q2q2 + _4q1 * az;
            s2 = 4.0f * q0q0 * q2 + _2q0 * ax + _4q2 * q3q3 - _2q3 * ay - _4q2 + _8q2 * q1q1 + _8q2 * q2q2 + _4q2 * az;
            s3 = 4.0f * q1q1 * q3 - _2q1 * ax + 4.0f * q2q2 * q3 - _2q2 * ay;
        }

        float s_norm_sq = s0 * s0 + s1 * s1 + s2 * s2 + s3 * s3;
        if (s_norm_sq > 0.0f) {
            recipNorm = invSqrt(s_norm_sq);
            s0 *= recipNorm; s1 *= recipNorm; s2 *= recipNorm; s3 *= recipNorm;
            qDot1 -= madgwick_beta * s0;
            qDot2 -= madgwick_beta * s1;
            qDot3 -= madgwick_beta * s2;
            qDot4 -= madgwick_beta * s3;
        }
    }

    q0 += qDot1 * dt;
    q1 += qDot2 * dt;
    q2 += qDot3 * dt;
    q3 += qDot4 * dt;

    q->w = q0; q->x = q1; q->y = q2; q->z = q3;
    quaternionNormalize(q);
}

float invSqrt(float x) {
    if (x <= 0.0f || isnan(x) || isinf(x)) {
        return 0.0f;
    }
    return 1.0f / sqrtf(x);
}
