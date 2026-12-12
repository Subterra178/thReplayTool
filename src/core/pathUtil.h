#pragma once
#include <filesystem>
#include <string>

// Shift-JISのパスを開けるようu8pathを経由
inline std::filesystem::path pathFromUtf8(const std::string& utf8) {
    return std::filesystem::u8path(utf8);
}
