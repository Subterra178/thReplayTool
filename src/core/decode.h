#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

// ブロック単位の並べ替えXOR復号
std::vector<uint8_t> decryptData(const std::vector<uint8_t>& data,
                                 uint32_t blockSize, uint8_t base, uint8_t add,
                                 bool resetPerBlock);

// LZSS展開(13bit, 4bit長さ+3, 辞書位置1, MSB~)
std::vector<uint8_t> unlzss(const std::vector<uint8_t>& src, size_t expectedSize);
