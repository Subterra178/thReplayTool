#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "core/replayData.h"

// 失敗時: ok=false
struct ParseResult {
    bool ok = false;
    std::string error;
    std::vector<ReplayData> stages;
};

ParseResult parseTh12(const std::vector<uint8_t>& file);
