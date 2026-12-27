#pragma once
#include <cstdint>
#include <vector>
#include "core/replayData.h"

// 東方紅魔郷(T6RP)のリプレイを読む
ParseResult parseTh06(const std::vector<uint8_t>& file);
