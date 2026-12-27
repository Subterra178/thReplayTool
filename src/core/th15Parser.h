#pragma once
#include <cstdint>
#include <vector>
#include "core/replayData.h"

// 東方紺珠伝(t15r)のリプレイを読む
ParseResult parseTh15(const std::vector<uint8_t>& file);
