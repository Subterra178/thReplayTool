#pragma once
#include <cstdint>
#include <vector>
#include "core/replayData.h"

// 東方地霊殿(t11r)のリプレイを読む
ParseResult parseTh11(const std::vector<uint8_t>& file);
