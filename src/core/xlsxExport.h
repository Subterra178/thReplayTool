#pragma once
#include <string>

#include "core/replayData.h"

bool writeFramesXlsx(const ReplayData& data, const std::string& sourcePath, const std::string& outPath);
