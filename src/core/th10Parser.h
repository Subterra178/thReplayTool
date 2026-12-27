#pragma once
#include <cstdint>
#include <vector>
#include "core/replayData.h"

// 東方風神録(t10r)のリプレイを読む
ParseResult parseTh10(const std::vector<uint8_t>& file);
