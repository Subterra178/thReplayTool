#pragma once
#include <string>

// Shift-JIS->UTF-8
// 変換不能バイトは"?"
std::string sjisToUtf8(const std::string& sjis);
