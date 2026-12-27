#include "core/decode.h"
#include <algorithm>

std::vector<uint8_t> decryptData(const std::vector<uint8_t>& data,
                                 uint32_t blockSize, uint8_t base, uint8_t add,
                                 bool resetPerBlock) {
    const size_t size = data.size();
    std::vector<uint8_t> out(data);
    size_t left = size;
    if (size % blockSize < blockSize / 4) left -= size % blockSize;
    if (left > 0) left -= size & 1; // 小さい奇数サイズでleftがアンダーフローしないように

    size_t pos = 0;
    uint8_t key = base;
    std::vector<uint8_t> tmp;
    while (left > 0) {
        const size_t bl = std::min<size_t>(blockSize, left);
        tmp.assign(bl, 0);
        if (resetPerBlock) key = base;

        long long o = static_cast<long long>(bl) - 1;
        const size_t firstHalf = (bl + 1) / 2;
        for (size_t j = 0; j < firstHalf; ++j) {
            tmp[static_cast<size_t>(o)] = static_cast<uint8_t>(data[pos + j] ^ key);
            key = static_cast<uint8_t>(key + add);
            o -= 2;
        }
        o = static_cast<long long>(bl) - 2;
        const size_t secondHalf = bl / 2;
        for (size_t j = 0; j < secondHalf; ++j) {
            tmp[static_cast<size_t>(o)] = static_cast<uint8_t>(data[pos + firstHalf + j] ^ key);
            key = static_cast<uint8_t>(key + add);
            o -= 2;
        }
        std::copy(tmp.begin(), tmp.end(), out.begin() + static_cast<std::ptrdiff_t>(pos));
        pos += bl;
        left -= bl;
    }
    return out;
}

std::vector<uint8_t> unlzss(const std::vector<uint8_t>& src, size_t expectedSize) {
    std::vector<uint8_t> out;
    out.reserve(expectedSize);
    std::vector<uint8_t> dict(0x2000, 0);
    size_t dictPos = 1;
    size_t bitPos = 0;
    const size_t totalBits = src.size() * 8;

    auto readBits = [&](int n) -> uint32_t {
        uint32_t v = 0;
        for (int i = 0; i < n; ++i) {
            uint32_t bit = 0;
            if (bitPos < totalBits) bit = (src[bitPos >> 3] >> (7 - (bitPos & 7))) & 1u;
            v = (v << 1) | bit;
            ++bitPos;
        }
        return v;
    };

    while ((bitPos >> 3) < src.size()) {
        if (readBits(1)) {
            const uint8_t c = static_cast<uint8_t>(readBits(8));
            out.push_back(c);
            dict[dictPos] = c;
            dictPos = (dictPos + 1) & 0x1fff;
        }
        else {
            const uint32_t index = readBits(13);
            if (index == 0) break;
            const uint32_t length = readBits(4) + 3;
            for (uint32_t k = 0; k < length; ++k) {
                const uint8_t c = dict[(index + k) & 0x1fff];
                out.push_back(c);
                dict[dictPos] = c;
                dictPos = (dictPos + 1) & 0x1fff;
            }
        }
    }
    return out;
}
