#include "core/sjis.h"

#include <cstdint>

namespace {

const uint16_t sjisTable[124][189] = {
#include "core/sjisTable.inc"
};

void appendUtf8(std::string& out, uint32_t cp) {
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

bool isLeadByte(unsigned char c) { return (c >= 0x81 && c <= 0x9F) || (c >= 0xE0 && c <= 0xFC); }
bool isTrailByte(unsigned char c) { return c >= 0x40 && c <= 0xFC && c != 0x7F; }

}

std::string sjisToUtf8(const std::string& sjis) {
    std::string out;
    out.reserve(sjis.size() * 2);
    for (size_t i = 0; i < sjis.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(sjis[i]);
        if (c < 0x80) {
            out.push_back(static_cast<char>(c));
        } else if (c >= 0xA1 && c <= 0xDF) {
            appendUtf8(out, 0xFF61u + (c - 0xA1u));
        } else if (isLeadByte(c) && i + 1 < sjis.size() && isTrailByte(static_cast<unsigned char>(sjis[i + 1]))) {
            const uint16_t cp = sjisTable[c - 0x81][static_cast<unsigned char>(sjis[i + 1]) - 0x40];
            if (cp) appendUtf8(out, cp);
            else out.push_back('?');
            ++i;
        } else {
            out.push_back('?');
        }
    }
    return out;
}
