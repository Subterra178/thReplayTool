#pragma once
#include <cstdint>
#include <vector>
#include "core/replayData.h"

// 東方妖々夢(T7RP)のリプレイを読む
ParseResult parseTh07(const std::vector<uint8_t>& file);
