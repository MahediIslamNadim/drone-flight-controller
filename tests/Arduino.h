#ifndef HOST_TEST_ARDUINO_H
#define HOST_TEST_ARDUINO_H

#include <stdint.h>
#include <math.h>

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

inline long map(long x, long in_min, long in_max, long out_min, long out_max) {
    return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

inline void pinMode(uint8_t, uint8_t) {}
inline void analogWriteFreq(uint32_t) {}
inline void analogWriteRange(uint32_t) {}
inline void analogWrite(uint8_t, int) {}

class ESP8266WebServer {
public:
    explicit ESP8266WebServer(int) {}
};

#endif
