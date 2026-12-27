#pragma once
#include <cstdint>
#include <vector>
#include "core/replayData.h"

// 東方虹龍洞(t18r)のリプレイを読む
ParseResult parseTh18(const std::vector<uint8_t>& file);
