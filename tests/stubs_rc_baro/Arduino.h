#ifndef HOST_RC_BARO_ARDUINO_H
#define HOST_RC_BARO_ARDUINO_H

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <string>

#define OUTPUT 1
#define INPUT 0
#define INPUT_PULLUP 2
#define RISING 1
#define HIGH 1
#define LOW 0
#define A0 17
#define IRAM_ATTR
#define PROGMEM
#define WIFI_AP 2

template <typename T, typename L, typename H>
inline T constrain(T val, L low, H high) {
    return (val < static_cast<T>(low))
        ? static_cast<T>(low)
        : ((val > static_cast<T>(high)) ? static_cast<T>(high) : val);
}

extern unsigned long g_mock_millis;
extern unsigned long g_mock_micros;
inline unsigned long millis() { return g_mock_millis; }
inline unsigned long micros() { return g_mock_micros; }
inline void pinMode(uint8_t, uint8_t) {}
inline int digitalPinToInterrupt(uint8_t pin) { return pin; }
inline void attachInterrupt(int, void (*)(), int) {}

class String {
public:
    std::string s;
    String() = default;
    String(const char *p) : s(p ? p : "") {}
    String(const std::string &v) : s(v) {}
    explicit String(int v) : s(std::to_string(v)) {}
    explicit String(unsigned int v) : s(std::to_string(v)) {}
    explicit String(uint8_t v) : s(std::to_string(v)) {}
    explicit String(uint16_t v) : s(std::to_string(v)) {}
    String(float v, int prec) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.*f", prec, v);
        s = buf;
    }
    const char *c_str() const { return s.c_str(); }
    size_t length() const { return s.size(); }
    bool operator==(const char *rhs) const { return s == (rhs ? rhs : ""); }
    String &operator+=(const String &rhs) { s += rhs.s; return *this; }
    String &operator+=(const char *rhs) { s += (rhs ? rhs : ""); return *this; }
    friend String operator+(const String &a, const String &b) { return String(a.s + b.s); }
    friend String operator+(const char *a, const String &b) { return String(std::string(a) + b.s); }
    friend String operator+(const String &a, const char *b) { return String(a.s + std::string(b)); }
};

class MockSerial {
public:
    void println(const char *) {}
    void printf(const char *, ...) {}
};
extern MockSerial Serial;

class MockWire {
public:
    uint8_t end_status = 0;
    void beginTransmission(uint8_t) {}
    uint8_t endTransmission() { return end_status; }
};
extern MockWire Wire;

class MockIP {
public:
    String toString() const { return String("192.168.4.1"); }
};

class MockWiFi {
public:
    void mode(int) {}
    void softAP(const char *, const char *) {}
    MockIP softAPIP() const { return MockIP(); }
};
extern MockWiFi WiFi;

class ESP8266WebServer {
public:
    int last_status = 0;
    String last_type;
    String last_body;
    std::map<std::string, std::string> args;

    explicit ESP8266WebServer(int) {}
    void on(const char *, std::function<void()>) {}
    void begin() {}
    bool hasArg(const char *k) const { return args.find(k) != args.end(); }
    String arg(const char *k) const {
        auto it = args.find(k);
        return (it != args.end()) ? String(it->second) : String("");
    }
    void send(int code, const char *type, const String &body) {
        last_status = code;
        last_type = String(type);
        last_body = body;
    }
    void send_P(int code, const char *type, const char *body) {
        last_status = code;
        last_type = String(type);
        last_body = String(body);
    }
};

#endif
