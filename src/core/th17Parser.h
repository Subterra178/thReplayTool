#pragma once
#include <cstdint>
#include <vector>
#include "core/replayData.h"

// 東方鬼形獣(t17r)のリプレイを読む
ParseResult parseTh17(const std::vector<uint8_t>& file);
