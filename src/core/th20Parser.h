#pragma once
#include <cstdint>
#include <vector>
#include "core/replayData.h"

// 東方錦上京(t20r)のリプレイを読む
ParseResult parseTh20(const std::vector<uint8_t>& file);
