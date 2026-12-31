#ifndef STUB_ARDUINO_H
#define STUB_ARDUINO_H

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#define A0 17

inline int g_mock_analog_value = 0;
inline unsigned long g_mock_millis = 0;

inline int analogRead(int) { return g_mock_analog_value; }
inline unsigned long millis() { return g_mock_millis; }

template <typename T, typename A, typename B>
inline T constrain(T x, A a, B b) {
    if (x < static_cast<T>(a)) return static_cast<T>(a);
    if (x > static_cast<T>(b)) return static_cast<T>(b);
    return x;
}

inline long map(long x, long in_min, long in_max, long out_min, long out_max) {
    return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

class MockSerial {
public:
    std::vector<uint8_t> tx_bytes;
    std::vector<std::string> lines;

    void clear() {
        tx_bytes.clear();
        lines.clear();
    }

    size_t write(uint8_t b) {
        tx_bytes.push_back(b);
        return 1;
    }

    size_t write(const uint8_t* buf, size_t len) {
        tx_bytes.insert(tx_bytes.end(), buf, buf + len);
        return len;
    }

    void println(const char* s) {
        lines.emplace_back(s ? s : "");
    }
};

inline MockSerial Serial;

#endif
