#pragma once
#include <cstdint>
#include <vector>
#include "core/replayData.h"

// 東方花映塚(T9RP)のリプレイを読む
ParseResult parseTh09(const std::vector<uint8_t>& file);
