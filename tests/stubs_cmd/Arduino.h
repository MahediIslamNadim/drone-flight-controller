#ifndef HOST_CMD_TEST_ARDUINO_H
#define HOST_CMD_TEST_ARDUINO_H

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <vector>

#define OUTPUT 1
#define INPUT 0
#define HIGH 1
#define LOW 0
#define A0 17
#define RAD_TO_DEG 57.29577951308232f

template <typename T, typename L, typename H>
inline T constrain(T val, L low, H high) {
    return (val < static_cast<T>(low))
        ? static_cast<T>(low)
        : ((val > static_cast<T>(high)) ? static_cast<T>(high) : val);
}

extern unsigned long g_mock_millis;
inline unsigned long millis() { return g_mock_millis; }
inline unsigned long micros() { return g_mock_millis * 1000UL; }
inline void delay(unsigned long) {}

class MockSerial {
public:
    std::vector<uint8_t> tx;
    int available() const { return 0; }
    int read() { return -1; }
    size_t write(uint8_t b) { tx.push_back(b); return 1; }
    size_t write(const uint8_t* buf, size_t len) {
        tx.insert(tx.end(), buf, buf + len);
        return len;
    }
    void println(const char*) {}
    void printf(const char*, ...) {}
};

extern MockSerial Serial;

class MockWire {
public:
    void beginTransmission(uint8_t) {}
    uint8_t endTransmission() { return 1; }
};

extern MockWire Wire;

class ESP8266WebServer {
public:
    explicit ESP8266WebServer(int) {}
};

#endif
