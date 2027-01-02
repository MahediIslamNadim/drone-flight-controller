#include "../esp8266_flight_controller/altitude_hold_ekf.h"

#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

int main() {
  using namespace fc;

  // 1. Reset and estimator convergence with baro + accel
  AltitudeHoldController ctrl;
  ctrl.reset(10.0f, 0.52f);
  assert(std::fabs(ctrl.state().altitude_m - 10.0f) < 1e-5f);

  // Climb at 1.0 m/s^2 for 1 second (100 steps at 100 Hz)
  float true_alt = 10.0f;
  float true_vel = 0.0f;
  const float dt = 0.01f;
  for (int i = 0; i < 100; ++i) {
    true_alt += true_vel * dt + 0.5f * 1.0f * dt * dt;
    true_vel += 1.0f * dt;
    ctrl.updateEstimator(1.0f, true_alt, dt);
  }
  assert(std::fabs(ctrl.state().altitude_m - true_alt) < 0.1f);
  assert(std::fabs(ctrl.state().climb_rate_mps - true_vel) < 0.15f);

  // 2. Barometer spike rejection (e.g. sudden 25m pressure glitch)
  const float before_spike = ctrl.state().altitude_m;
  ctrl.updateEstimator(0.0f, before_spike + 25.0f, dt);
  assert(ctrl.state().rejected_baro_spikes == 1);
  assert(std::fabs(ctrl.state().altitude_m - before_spike) < 0.2f);

  // 3. NaN/Inf resilience
  ctrl.updateEstimator(std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), dt);
  assert(std::isfinite(ctrl.state().altitude_m));
  assert(std::isfinite(ctrl.state().climb_rate_mps));

  // 4. Bumpless engage and altitude hold throttle response
  ctrl.reset(5.0f, 0.50f);
  ctrl.engage(0.50f);
  const float hover_cmd = ctrl.computeThrottle(dt, 0.0f);
  assert(std::fabs(hover_cmd - 0.50f) < 0.01f);

  // Target above current altitude -> throttle increases
  ctrl.setTargetAltitude(7.0f);
  const float climb_cmd = ctrl.computeThrottle(dt, 0.0f);
  assert(climb_cmd > 0.50f && climb_cmd <= 0.75f);

  // Target below current altitude -> throttle decreases
  ctrl.setTargetAltitude(3.0f);
  const float descend_cmd = ctrl.computeThrottle(dt, 0.0f);
  assert(descend_cmd < 0.50f && descend_cmd >= 0.25f);

  // Disengage returns hover throttle cleanly
  ctrl.disengage();
  assert(!ctrl.state().engaged);
  assert(std::fabs(ctrl.computeThrottle(dt, 0.5f) - 0.50f) < 1e-5f);

  std::cout << "All AltitudeHoldController C++17 tests passed!\n";
  return 0;
}
