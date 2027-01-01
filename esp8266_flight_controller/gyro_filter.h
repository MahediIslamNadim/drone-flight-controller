#pragma once

#include <cmath>
#include <cstdint>

namespace fc {

inline constexpr float kPi = 3.14159265358979323846f;

/**
 * Embedded-safe 1st-order PT1 low-pass filter (zero heap, NaN-safe).
 */
class Pt1Filter {
public:
    Pt1Filter() = default;

    bool configure(float sampleHz, float cutoffHz) {
        if (!std::isfinite(sampleHz) || !std::isfinite(cutoffHz) || sampleHz <= 0.0f || cutoffHz <= 0.0f) {
            alpha_ = 1.0f;  // Pass-through on invalid config
            configured_ = false;
            return false;
        }
        const float nyquist = 0.49f * sampleHz;
        const float clampedCutoff = (cutoffHz > nyquist) ? nyquist : cutoffHz;
        const float dt = 1.0f / sampleHz;
        const float rc = 1.0f / (2.0f * kPi * clampedCutoff);
        alpha_ = dt / (rc + dt);
        configured_ = true;
        return true;
    }

    float apply(float input) {
        if (!std::isfinite(input)) {
            return state_;
        }
        if (!initialized_) {
            state_ = input;
            initialized_ = true;
            return state_;
        }
        state_ += alpha_ * (input - state_);
        return state_;
    }

    void reset(float value = 0.0f) {
        state_ = std::isfinite(value) ? value : 0.0f;
        initialized_ = false;
    }

    float state() const { return state_; }
    float alpha() const { return alpha_; }
    bool isConfigured() const { return configured_; }

private:
    float alpha_ = 1.0f;
    float state_ = 0.0f;
    bool initialized_ = false;
    bool configured_ = false;
};

/**
 * Direct Form II Transposed 2nd-order Biquad Notch Filter for rejecting
 * motor/propeller frame resonance frequencies on MPU6050 gyro axes.
 */
class BiquadNotchFilter {
public:
    BiquadNotchFilter() = default;

    bool configureNotch(float sampleHz, float centerHz, float qFactor = 2.0f) {
        if (!std::isfinite(sampleHz) || !std::isfinite(centerHz) || !std::isfinite(qFactor) ||
            sampleHz <= 0.0f || centerHz <= 0.0f || qFactor <= 0.0f) {
            setBypass();
            return false;
        }
        const float maxCenter = 0.48f * sampleHz;
        if (centerHz >= maxCenter) {
            setBypass();
            return false;
        }

        const float omega = 2.0f * kPi * (centerHz / sampleHz);
        const float sn = std::sin(omega);
        const float cs = std::cos(omega);
        const float alpha = sn / (2.0f * qFactor);

        const float a0 = 1.0f + alpha;
        b0_ = 1.0f / a0;
        b1_ = (-2.0f * cs) / a0;
        b2_ = 1.0f / a0;
        a1_ = (-2.0f * cs) / a0;
        a2_ = (1.0f - alpha) / a0;
        configured_ = true;
        return true;
    }

    float apply(float input) {
        if (!std::isfinite(input)) {
            return lastOutput_;
        }
        const float output = b0_ * input + z1_;
        z1_ = b1_ * input - a1_ * output + z2_;
        z2_ = b2_ * input - a2_ * output;
        if (!std::isfinite(output) || !std::isfinite(z1_) || !std::isfinite(z2_)) {
            reset();
            return lastOutput_;
        }
        lastOutput_ = output;
        return output;
    }

    void reset() {
        z1_ = 0.0f;
        z2_ = 0.0f;
        lastOutput_ = 0.0f;
    }

    bool isConfigured() const { return configured_; }

private:
    void setBypass() {
        b0_ = 1.0f;
        b1_ = 0.0f;
        b2_ = 0.0f;
        a1_ = 0.0f;
        a2_ = 0.0f;
        configured_ = false;
    }

    float b0_ = 1.0f;
    float b1_ = 0.0f;
    float b2_ = 0.0f;
    float a1_ = 0.0f;
    float a2_ = 0.0f;
    float z1_ = 0.0f;
    float z2_ = 0.0f;
    float lastOutput_ = 0.0f;
    bool configured_ = false;
};

struct GyroSample3D {
    float roll = 0.0f;
    float pitch = 0.0f;
    float yaw = 0.0f;
};

/**
 * 3-axis cascaded Gyro Filter Bank (Biquad Notch -> PT1 Low-Pass).
 */
class GyroFilterBank {
public:
    bool configure(float sampleHz, float lpfCutoffHz, float notchCenterHz, float notchQ = 2.0f) {
        bool ok = true;
        for (int i = 0; i < 3; ++i) {
            ok = notch_[i].configureNotch(sampleHz, notchCenterHz, notchQ) && ok;
            ok = lpf_[i].configure(sampleHz, lpfCutoffHz) && ok;
        }
        return ok;
    }

    GyroSample3D apply(const GyroSample3D& raw) {
        return {
            lpf_[0].apply(notch_[0].apply(raw.roll)),
            lpf_[1].apply(notch_[1].apply(raw.pitch)),
            lpf_[2].apply(notch_[2].apply(raw.yaw)),
        };
    }

    void reset() {
        for (int i = 0; i < 3; ++i) {
            notch_[i].reset();
            lpf_[i].reset();
        }
    }

private:
    BiquadNotchFilter notch_[3];
    Pt1Filter lpf_[3];
};

}  // namespace fc
