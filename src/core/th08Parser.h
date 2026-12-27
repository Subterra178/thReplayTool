#pragma once
#include <cstdint>
#include <vector>
#include "core/replayData.h"

// 東方永夜抄(T8RP)のリプレイを読む
ParseResult parseTh08(const std::vector<uint8_t>& file);
