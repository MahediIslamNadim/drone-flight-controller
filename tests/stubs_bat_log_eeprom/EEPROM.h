#ifndef STUB_EEPROM_H
#define STUB_EEPROM_H

#include <cstdint>
#include <cstring>
#include <vector>

class MockEEPROM {
public:
    std::vector<uint8_t> mem;
    int commit_count = 0;

    MockEEPROM() : mem(2048, 0xFF) {}

    void reset(uint8_t fill = 0xFF) {
        mem.assign(2048, fill);
        commit_count = 0;
    }

    template <typename T>
    T& get(int idx, T& t) {
        if (idx >= 0 && static_cast<size_t>(idx) + sizeof(T) <= mem.size()) {
            std::memcpy(&t, mem.data() + idx, sizeof(T));
        }
        return t;
    }

    template <typename T>
    const T& put(int idx, const T& t) {
        if (idx >= 0 && static_cast<size_t>(idx) + sizeof(T) <= mem.size()) {
            std::memcpy(mem.data() + idx, &t, sizeof(T));
        }
        return t;
    }

    bool commit() {
        commit_count++;
        return true;
    }
};

inline MockEEPROM EEPROM;

#endif
