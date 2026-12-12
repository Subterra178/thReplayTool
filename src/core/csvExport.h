#pragma once
#include <string>
#include "core/replayData.h"

// 成功なら true(CSVの書き出し)
bool writeFramesCsv(const ReplayData& data, const std::string& path);
