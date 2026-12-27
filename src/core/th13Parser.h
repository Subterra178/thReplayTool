#pragma once
#include <cstdint>
#include <vector>
#include "core/replayData.h"

// 東方神霊廟(t13r)のリプレイを読む
ParseResult parseTh13(const std::vector<uint8_t>& file);
