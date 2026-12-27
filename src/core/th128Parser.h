#pragma once
#include <cstdint>
#include <vector>
#include "core/replayData.h"

// 妖精大戦争(128r)のリプレイを読む
ParseResult parseTh128(const std::vector<uint8_t>& file);
