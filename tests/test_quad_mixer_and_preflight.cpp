#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

#include "../esp8266_flight_controller/quad_mixer_and_preflight.h"

namespace {

bool approx(float a, float b, float eps = 1e-3f) {
  return std::fabs(a - b) <= eps;
}

void testNominalHoverAndDisarmed() {
  const auto disarmed = fc::mixQuadXWithDesaturation(1500.0f, 50.0f, 20.0f, 10.0f, 1000.0f, 2000.0f, false);
  for (float pwm : disarmed.motor_pwm) {
    assert(approx(pwm, 1000.0f));
  }
  assert(!disarmed.failsafe_triggered);

  const auto hover = fc::mixQuadXWithDesaturation(1400.0f, 20.0f, 10.0f, 5.0f, 1000.0f, 2000.0f, true);
  assert(!hover.desaturated);
  assert(approx(hover.motor_pwm[0], 1395.0f));  // -20 + 10 + 5
  assert(approx(hover.motor_pwm[1], 1365.0f));  // -20 - 10 - 5
  assert(approx(hover.motor_pwm[2], 1415.0f));  // +20 - 10 + 5
  assert(approx(hover.motor_pwm[3], 1425.0f));  // +20 + 10 - 5
}

void testDesaturationPreservesAuthority() {
  // High throttle + roll command would clip M2/M3 above 2000 without desaturation
  const auto sat = fc::mixQuadXWithDesaturation(1950.0f, 100.0f, 0.0f, 0.0f, 1000.0f, 2000.0f, true);
  assert(sat.desaturated);
  assert(approx(sat.motor_pwm[2], 2000.0f));
  assert(approx(sat.motor_pwm[3], 2000.0f));
  // Roll differential (200 PWM) is preserved by shifting throttle down to 1900
  assert(approx(sat.motor_pwm[0], 1800.0f));
  assert(approx(sat.motor_pwm[1], 1800.0f));

  // Extreme attitude command exceeding full 1000-PWM span scales proportionally
  const auto extreme = fc::mixQuadXWithDesaturation(1500.0f, 800.0f, 0.0f, 0.0f, 1000.0f, 2000.0f, true);
  assert(extreme.desaturated);
  assert(approx(extreme.motor_pwm[0], 1000.0f));
  assert(approx(extreme.motor_pwm[2], 2000.0f));
}

void testNanFailsafe() {
  const float nan_val = std::numeric_limits<float>::quiet_NaN();
  const auto res = fc::mixQuadXWithDesaturation(1500.0f, nan_val, 0.0f, 0.0f, 1000.0f, 2000.0f, true);
  assert(res.failsafe_triggered);
  for (float pwm : res.motor_pwm) {
    assert(approx(pwm, 1000.0f));
  }
}

void testBatteryCompensation() {
  assert(approx(fc::computeBatteryVoltageCompensation(4.2f), 1.0f));
  assert(approx(fc::computeBatteryVoltageCompensation(3.8f), 1.0f));
  const float sag = fc::computeBatteryVoltageCompensation(3.5f, 3.8f, 3.3f, 1.20f);
  assert(approx(sag, 3.8f / 3.5f));
  // Deep sag clamped at max_boost
  const float deep = fc::computeBatteryVoltageCompensation(3.0f, 3.8f, 3.3f, 1.15f);
  assert(approx(deep, 1.15f));
  assert(approx(fc::computeBatteryVoltageCompensation(std::numeric_limits<float>::quiet_NaN()), 1.0f));
}

void testPreArmInterlocks() {
  fc::PreArmState clean{};
  clean.imu_calibrated = true;
  clean.rc_link_valid = true;
  clean.throttle_pwm = 1010.0f;
  clean.roll_deg = 2.5f;
  clean.pitch_deg = -1.5f;
  clean.cell_voltage_v = 3.95f;

  const auto ok = fc::evaluatePreArmChecks(clean);
  assert(ok.can_arm);
  assert(ok.failure_flags == fc::PREARM_OK);

  fc::PreArmState unsafe{};
  unsafe.imu_calibrated = false;
  unsafe.rc_link_valid = false;
  unsafe.throttle_pwm = 1200.0f;
  unsafe.roll_deg = 32.0f;
  unsafe.pitch_deg = 0.0f;
  unsafe.cell_voltage_v = 3.30f;

  const auto fail = fc::evaluatePreArmChecks(unsafe);
  assert(!fail.can_arm);
  assert((fail.failure_flags & fc::PREARM_FAIL_IMU_UNCALIBRATED) != 0);
  assert((fail.failure_flags & fc::PREARM_FAIL_RC_LOST) != 0);
  assert((fail.failure_flags & fc::PREARM_FAIL_THROTTLE_HIGH) != 0);
  assert((fail.failure_flags & fc::PREARM_FAIL_TILT_EXCESSIVE) != 0);
  assert((fail.failure_flags & fc::PREARM_FAIL_LOW_BATTERY) != 0);

  clean.roll_deg = std::numeric_limits<float>::quiet_NaN();
  const auto nan_fail = fc::evaluatePreArmChecks(clean);
  assert(!nan_fail.can_arm);
  assert((nan_fail.failure_flags & fc::PREARM_FAIL_SENSOR_NAN) != 0);
}

}  // namespace

int main() {
  testNominalHoverAndDisarmed();
  testDesaturationPreservesAuthority();
  testNanFailsafe();
  testBatteryCompensation();
  testPreArmInterlocks();
  std::cout << "All 5 quad_mixer_and_preflight C++17 tests passed.\n";
  return 0;
}
