#pragma once
#include <cstdint>
#include <vector>
#include "core/replayData.h"

// ダブルスポイラー(t125)のリプレイを読む
ParseResult parseTh125(const std::vector<uint8_t>& file);
