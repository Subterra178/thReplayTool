#pragma once
#include <cstdint>
#include <vector>
#include "core/replayData.h"

// 東方紅魔郷 New Classic(T6RP)のリプレイを読む
ParseResult parseTh06nc(const std::vector<uint8_t>& file);
