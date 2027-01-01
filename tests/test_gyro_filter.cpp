#include "../esp8266_flight_controller/gyro_filter.h"

#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>

namespace {

float measureSteadyStateRms(fc::BiquadNotchFilter& filter, float sampleHz, float signalHz) {
    filter.reset();
    const int settleSamples = static_cast<int>(sampleHz * 0.5f);
    const int measureSamples = static_cast<int>(sampleHz * 0.5f);
    double sumSq = 0.0;
    for (int n = 0; n < settleSamples + measureSamples; ++n) {
        const float t = static_cast<float>(n) / sampleHz;
        const float x = std::sin(2.0f * fc::kPi * signalHz * t);
        const float y = filter.apply(x);
        if (n >= settleSamples) {
            sumSq += static_cast<double>(y) * static_cast<double>(y);
        }
    }
    return static_cast<float>(std::sqrt(sumSq / static_cast<double>(measureSamples)));
}

void testPt1LowPassAndNaNGuard() {
    fc::Pt1Filter lpf;
    assert(lpf.configure(500.0f, 40.0f));
    assert(lpf.isConfigured());

    // Step response converges toward 10.0
    float y = 0.0f;
    for (int i = 0; i < 200; ++i) {
        y = lpf.apply(10.0f);
    }
    assert(std::fabs(y - 10.0f) < 0.01f);

    // NaN / Inf must not corrupt filter state
    const float nanVal = std::numeric_limits<float>::quiet_NaN();
    const float infVal = std::numeric_limits<float>::infinity();
    assert(std::fabs(lpf.apply(nanVal) - y) < 1e-5f);
    assert(std::fabs(lpf.apply(infVal) - y) < 1e-5f);

    // Invalid config falls back cleanly
    assert(!lpf.configure(0.0f, 40.0f));
    assert(!lpf.isConfigured());
}

void testBiquadNotchAttenuationAndPassband() {
    fc::BiquadNotchFilter notch;
    const float sampleHz = 500.0f;
    const float notchHz = 120.0f;
    assert(notch.configureNotch(sampleHz, notchHz, 3.0f));
    assert(notch.isConfigured());

    // Unity DC passband
    notch.reset();
    float dcOut = 0.0f;
    for (int i = 0; i < 400; ++i) {
        dcOut = notch.apply(5.0f);
    }
    assert(std::fabs(dcOut - 5.0f) < 0.01f);

    // Strong attenuation at 120 Hz (> 25 dB -> RMS < 0.04 for unit-amplitude sine with RMS 0.707)
    const float rmsAtNotch = measureSteadyStateRms(notch, sampleHz, notchHz);
    assert(rmsAtNotch < 0.04f);

    // Low-frequency flight control band (5 Hz) stays near unity (RMS ~0.707)
    const float rmsPassband = measureSteadyStateRms(notch, sampleHz, 5.0f);
    assert(rmsPassband > 0.68f && rmsPassband < 0.73f);

    // Nyquist violation rejected safely
    assert(!notch.configureNotch(500.0f, 260.0f, 2.0f));
    assert(!notch.isConfigured());
}

void testGyroFilterBank3Axis() {
    fc::GyroFilterBank bank;
    assert(bank.configure(500.0f, 60.0f, 130.0f, 2.5f));

    fc::GyroSample3D out{};
    for (int n = 0; n < 300; ++n) {
        const float t = static_cast<float>(n) / 500.0f;
        const float noise = 20.0f * std::sin(2.0f * fc::kPi * 130.0f * t);
        out = bank.apply({15.0f + noise, -10.0f + noise, 0.0f + noise});
    }
    assert(std::fabs(out.roll - 15.0f) < 0.5f);
    assert(std::fabs(out.pitch - (-10.0f)) < 0.5f);
    assert(std::fabs(out.yaw) < 0.5f);

    // NaN injection on a single axis leaves other axes clean
    const float nanVal = std::numeric_limits<float>::quiet_NaN();
    const fc::GyroSample3D faultOut = bank.apply({nanVal, -10.0f, 0.0f});
    assert(std::isfinite(faultOut.roll));
    assert(std::isfinite(faultOut.pitch));
    assert(std::isfinite(faultOut.yaw));

    bank.reset();
    const fc::GyroSample3D postReset = bank.apply({0.0f, 0.0f, 0.0f});
    assert(std::fabs(postReset.roll) < 1e-5f);
}

}  // namespace

int main() {
    testPt1LowPassAndNaNGuard();
    testBiquadNotchAttenuationAndPassband();
    testGyroFilterBank3Axis();
    std::cout << "ALL 3 GYRO FILTER TEST SUITES PASSED\n";
    return 0;
}
