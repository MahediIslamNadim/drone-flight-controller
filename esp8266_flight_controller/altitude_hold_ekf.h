#pragma once

#include <cmath>
#include <cstdint>

namespace fc {

struct AltitudeHoldConfig {
  float kp_alt = 1.2f;             // Altitude error (m) -> target climb rate (m/s)
  float kp_vel = 0.22f;            // Climb rate error (m/s) -> throttle correction
  float ki_vel = 0.08f;            // Integral trim for hover throttle drift
  float kd_vel = 0.03f;            // Damping on climb rate change
  float max_climb_rate_mps = 2.5f;
  float max_descent_rate_mps = -2.0f;
  float max_throttle_delta = 0.25f; // +/- 25% around hover throttle
  float integral_limit = 0.15f;
  float baro_gain_alt = 0.06f;      // Complementary baro altitude correction gain
  float baro_gain_vel = 0.02f;      // Complementary baro velocity correction gain
  float max_baro_innovation_m = 4.0f; // Reject prop-wash / sudden pressure spikes
};

struct AltitudeState {
  float altitude_m = 0.0f;
  float climb_rate_mps = 0.0f;
  float target_altitude_m = 0.0f;
  float hover_throttle = 0.5f;
  bool engaged = false;
  uint32_t rejected_baro_spikes = 0;
};

class AltitudeHoldController {
 public:
  explicit AltitudeHoldController(const AltitudeHoldConfig& cfg = AltitudeHoldConfig{})
      : cfg_(cfg) {}

  void reset(float initial_baro_alt_m = 0.0f, float hover_throttle = 0.5f) {
    state_ = AltitudeState{};
    if (std::isfinite(initial_baro_alt_m)) {
      state_.altitude_m = initial_baro_alt_m;
      state_.target_altitude_m = initial_baro_alt_m;
    }
    state_.hover_throttle = clampf(hover_throttle, 0.2f, 0.8f);
    vel_integral_ = 0.0f;
    prev_climb_rate_ = 0.0f;
  }

  void engage(float current_throttle) {
    state_.target_altitude_m = state_.altitude_m;
    state_.hover_throttle = clampf(current_throttle, 0.2f, 0.8f);
    vel_integral_ = 0.0f;
    prev_climb_rate_ = state_.climb_rate_mps;
    state_.engaged = true;
  }

  void disengage() {
    state_.engaged = false;
    vel_integral_ = 0.0f;
  }

  void setTargetAltitude(float target_m) {
    if (std::isfinite(target_m)) {
      state_.target_altitude_m = target_m;
    }
  }

  /**
   * Predict vertical position & velocity from earth-frame vertical acceleration (m/s^2, gravity removed),
   * then fuse barometric altitude (m) with spike rejection.
   */
  void updateEstimator(float accel_z_mps2, float baro_alt_m, float dt_sec) {
    if (!std::isfinite(dt_sec) || dt_sec <= 0.0f || dt_sec > 0.2f) {
      return;
    }

    if (std::isfinite(accel_z_mps2)) {
      const float az = clampf(accel_z_mps2, -30.0f, 30.0f);
      state_.altitude_m += state_.climb_rate_mps * dt_sec + 0.5f * az * dt_sec * dt_sec;
      state_.climb_rate_mps += az * dt_sec;
    }

    if (std::isfinite(baro_alt_m)) {
      const float innovation = baro_alt_m - state_.altitude_m;
      if (std::fabs(innovation) > cfg_.max_baro_innovation_m) {
        state_.rejected_baro_spikes += 1;
        // Gently pull toward clamped innovation so prolonged drift can still recover
        const float clamped = clampf(innovation, -cfg_.max_baro_innovation_m, cfg_.max_baro_innovation_m);
        state_.altitude_m += cfg_.baro_gain_alt * 0.25f * clamped;
      } else {
        state_.altitude_m += cfg_.baro_gain_alt * innovation;
        state_.climb_rate_mps += cfg_.baro_gain_vel * (innovation / dt_sec) * dt_sec;
      }
    }
  }

  /**
   * Compute normalized throttle output [0.0, 1.0].
   * pilot_stick_norm in [-1.0, 1.0] (0.0 = center) lets pilot adjust target altitude smoothly.
   */
  float computeThrottle(float dt_sec, float pilot_stick_norm = 0.0f) {
    if (!state_.engaged || !std::isfinite(dt_sec) || dt_sec <= 0.0f || dt_sec > 0.2f) {
      return state_.hover_throttle;
    }

    if (std::isfinite(pilot_stick_norm) && std::fabs(pilot_stick_norm) > 0.1f) {
      const float scaled = clampf(pilot_stick_norm, -1.0f, 1.0f);
      const float rate = scaled > 0.0f ? scaled * cfg_.max_climb_rate_mps : scaled * std::fabs(cfg_.max_descent_rate_mps);
      state_.target_altitude_m += rate * dt_sec;
    }

    const float alt_error = state_.target_altitude_m - state_.altitude_m;
    const float target_climb = clampf(alt_error * cfg_.kp_alt, cfg_.max_descent_rate_mps, cfg_.max_climb_rate_mps);
    const float vel_error = target_climb - state_.climb_rate_mps;

    vel_integral_ = clampf(vel_integral_ + vel_error * cfg_.ki_vel * dt_sec, -cfg_.integral_limit, cfg_.integral_limit);
    const float d_vel = (state_.climb_rate_mps - prev_climb_rate_) / dt_sec;
    prev_climb_rate_ = state_.climb_rate_mps;

    const float raw_delta = (vel_error * cfg_.kp_vel) + vel_integral_ - (d_vel * cfg_.kd_vel);
    const float delta = clampf(raw_delta, -cfg_.max_throttle_delta, cfg_.max_throttle_delta);
    return clampf(state_.hover_throttle + delta, 0.0f, 1.0f);
  }

  const AltitudeState& state() const { return state_; }

 private:
  static float clampf(float v, float lo, float hi) {
    if (!std::isfinite(v)) return lo;
    return v < lo ? lo : (v > hi ? hi : v);
  }

  AltitudeHoldConfig cfg_;
  AltitudeState state_;
  float vel_integral_ = 0.0f;
  float prev_climb_rate_ = 0.0f;
};

}  // namespace fc
