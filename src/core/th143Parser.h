#pragma once
#include <cstdint>
#include <vector>
#include "core/replayData.h"

// 弾幕アマノジャク(t143)のリプレイを読む
ParseResult parseTh143(const std::vector<uint8_t>& file);
