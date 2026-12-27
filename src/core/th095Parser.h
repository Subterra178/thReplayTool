#pragma once
#include <cstdint>
#include <vector>
#include "core/replayData.h"

// 東方文花帖(t95r)のリプレイを読む
ParseResult parseTh095(const std::vector<uint8_t>& file);
