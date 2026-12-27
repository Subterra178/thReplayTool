#pragma once
#include <cstdint>
#include <vector>
#include "core/replayData.h"

// 秘封ナイトメアダイアリー(t156)のリプレイを読む
ParseResult parseTh165(const std::vector<uint8_t>& file);
