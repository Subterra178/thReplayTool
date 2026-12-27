#pragma once
#include <cstdint>
#include <vector>
#include "core/replayData.h"

// 先頭のマジックでゲームを判定して読む
// 対応: 東方紅魔郷(T6RP) / 東方星蓮船(t12r)
ParseResult parseReplay(const std::vector<uint8_t>& file);
