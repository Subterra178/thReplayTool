#pragma once
#include <cstdint>
#include <vector>
#include "core/replayData.h"

// 東方輝針城(マジックはth13と同じt13r)のリプレイを読む
ParseResult parseTh14(const std::vector<uint8_t>& file);
