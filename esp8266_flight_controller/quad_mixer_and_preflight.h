#ifndef QUAD_MIXER_AND_PREFLIGHT_H
#define QUAD_MIXER_AND_PREFLIGHT_H

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace fc {

enum PreArmFailureFlag : uint32_t {
  PREARM_OK = 0u,
  PREARM_FAIL_IMU_UNCALIBRATED = 1u << 0,
  PREARM_FAIL_RC_LOST = 1u << 1,
  PREARM_FAIL_THROTTLE_HIGH = 1u << 2,
  PREARM_FAIL_TILT_EXCESSIVE = 1u << 3,
  PREARM_FAIL_LOW_BATTERY = 1u << 4,
  PREARM_FAIL_SENSOR_NAN = 1u << 5,
};

struct PreArmState {
  bool imu_calibrated = false;
  bool rc_link_valid = false;
  float throttle_pwm = 1000.0f;
  float roll_deg = 0.0f;
  float pitch_deg = 0.0f;
  float cell_voltage_v = 0.0f;
};

struct PreArmResult {
  bool can_arm = false;
  uint32_t failure_flags = PREARM_OK;
};

struct MixerOutput {
  // M0: Front-Right (CCW), M1: Rear-Right (CW), M2: Rear-Left (CCW), M3: Front-Left (CW)
  std::array<float, 4> motor_pwm = {1000.0f, 1000.0f, 1000.0f, 1000.0f};
  bool desaturated = false;
  bool failsafe_triggered = false;
};

inline bool isFiniteFloat(float v) {
  return std::isfinite(v);
}

/**
 * Quad-X motor mixer with desaturation scaling and fail-safe NaN/disarmed guard.
 *
 * Sign conventions:
 *  - +roll  : roll right (left motors up, right motors down)
 *  - +pitch : pitch nose up (front motors up, rear motors down)
 *  - +yaw   : yaw clockwise (CCW motors M0,M2 up; CW motors M1,M3 down)
 */
inline MixerOutput mixQuadXWithDesaturation(
    float throttle_pwm,
    float roll_cmd,
    float pitch_cmd,
    float yaw_cmd,
    float min_pwm = 1000.0f,
    float max_pwm = 2000.0f,
    bool armed = true) {
  MixerOutput out{};
  if (min_pwm >= max_pwm || !isFiniteFloat(min_pwm) || !isFiniteFloat(max_pwm)) {
    out.motor_pwm.fill(1000.0f);
    out.failsafe_triggered = true;
    return out;
  }

  if (!armed ||
      !isFiniteFloat(throttle_pwm) ||
      !isFiniteFloat(roll_cmd) ||
      !isFiniteFloat(pitch_cmd) ||
      !isFiniteFloat(yaw_cmd)) {
    out.motor_pwm.fill(min_pwm);
    out.failsafe_triggered = armed;
    return out;
  }

  const float clamped_throttle = std::clamp(throttle_pwm, min_pwm, max_pwm);
  const float span = max_pwm - min_pwm;

  // Compute differential attitude mix before adding throttle
  std::array<float, 4> mix = {
      -roll_cmd + pitch_cmd + yaw_cmd,  // M0: Front-Right (CCW)
      -roll_cmd - pitch_cmd - yaw_cmd,  // M1: Rear-Right (CW)
      +roll_cmd - pitch_cmd + yaw_cmd,  // M2: Rear-Left (CCW)
      +roll_cmd + pitch_cmd - yaw_cmd,  // M3: Front-Left (CW)
  };

  float mix_min = *std::min_element(mix.begin(), mix.end());
  float mix_max = *std::max_element(mix.begin(), mix.end());
  const float mix_range = mix_max - mix_min;

  // Step 1: If attitude differential itself exceeds full PWM span, scale it down proportionally
  if (mix_range > span && mix_range > 0.0f) {
    const float scale = span / mix_range;
    for (float& m : mix) {
      m *= scale;
    }
    mix_min *= scale;
    mix_max *= scale;
    out.desaturated = true;
  }

  // Step 2: Shift throttle offset if raw output would exceed [min_pwm, max_pwm]
  float base = clamped_throttle;
  if (base + mix_max > max_pwm) {
    base = max_pwm - mix_max;
    out.desaturated = true;
  } else if (base + mix_min < min_pwm) {
    base = min_pwm - mix_min;
    out.desaturated = true;
  }

  for (size_t i = 0; i < 4; ++i) {
    out.motor_pwm[i] = std::clamp(base + mix[i], min_pwm, max_pwm);
  }
  return out;
}

/**
 * Computes a bounded battery-sag compensation multiplier (>= 1.0) so hover
 * thrust remains steady as LiPo cell voltage drops under load.
 */
inline float computeBatteryVoltageCompensation(
    float cell_voltage_v,
    float nominal_cell_v = 3.8f,
    float min_cell_v = 3.3f,
    float max_boost = 1.20f) {
  if (!isFiniteFloat(cell_voltage_v) ||
      !isFiniteFloat(nominal_cell_v) ||
      !isFiniteFloat(min_cell_v) ||
      !isFiniteFloat(max_boost) ||
      nominal_cell_v <= min_cell_v ||
      max_boost < 1.0f) {
    return 1.0f;
  }
  if (cell_voltage_v >= nominal_cell_v) {
    return 1.0f;
  }
  const float clamped_v = std::max(cell_voltage_v, min_cell_v);
  const float ratio = nominal_cell_v / clamped_v;
  return std::clamp(ratio, 1.0f, max_boost);
}

/**
 * Evaluates all pre-arm safety interlocks and returns a bitmask of failures.
 */
inline PreArmResult evaluatePreArmChecks(
    const PreArmState& state,
    float max_arm_throttle_pwm = 1050.0f,
    float max_arm_tilt_deg = 25.0f,
    float min_cell_voltage_v = 3.50f) {
  uint32_t flags = PREARM_OK;

  if (!isFiniteFloat(state.throttle_pwm) ||
      !isFiniteFloat(state.roll_deg) ||
      !isFiniteFloat(state.pitch_deg) ||
      !isFiniteFloat(state.cell_voltage_v)) {
    flags |= PREARM_FAIL_SENSOR_NAN;
  }

  if (!state.imu_calibrated) {
    flags |= PREARM_FAIL_IMU_UNCALIBRATED;
  }
  if (!state.rc_link_valid) {
    flags |= PREARM_FAIL_RC_LOST;
  }
  if (isFiniteFloat(state.throttle_pwm) && state.throttle_pwm > max_arm_throttle_pwm) {
    flags |= PREARM_FAIL_THROTTLE_HIGH;
  }
  if (isFiniteFloat(state.roll_deg) && isFiniteFloat(state.pitch_deg) &&
      (std::fabs(state.roll_deg) > max_arm_tilt_deg ||
       std::fabs(state.pitch_deg) > max_arm_tilt_deg)) {
    flags |= PREARM_FAIL_TILT_EXCESSIVE;
  }
  if (isFiniteFloat(state.cell_voltage_v) && state.cell_voltage_v < min_cell_voltage_v) {
    flags |= PREARM_FAIL_LOW_BATTERY;
  }

  return PreArmResult{flags == PREARM_OK, flags};
}

}  // namespace fc

#endif  // QUAD_MIXER_AND_PREFLIGHT_H
