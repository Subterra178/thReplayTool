#pragma once
#include <cstdint>
#include <vector>

struct KeyDef {
    const char* name;
    uint16_t mask;
    bool estimated;
    bool isDirection;
};

inline const std::vector<KeyDef>& th12Keys() {
    static const std::vector<KeyDef> keys = {
        {"Shot 0x1", 0x1, false, false},
        {"Bomb 0x2", 0x2, false, false},
        {"Focus 0x8*", 0x8, true, false},
        {"Up 0x10", 0x10, true, true},
        {"Down 0x20", 0x20, true, true},
        {"Left 0x40", 0x40, true, true},
        {"Right 0x80", 0x80, true, true},
        {"Skip 0x200*", 0x200, true, false},
        {"Key 0x400*", 0x400, true, false},
    };
    return keys;
}
