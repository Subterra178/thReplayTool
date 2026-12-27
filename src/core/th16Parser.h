#pragma once
#include <cstdint>
#include <vector>
#include "core/replayData.h"

// 東方天空璋(t16r)のリプレイを読む
ParseResult parseTh16(const std::vector<uint8_t>& file);
