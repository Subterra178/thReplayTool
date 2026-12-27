#include "core/replayParser.h"
#include <cstring>
#include "core/th06Parser.h"
#include "core/th06ncParser.h"
#include "core/th07Parser.h"
#include "core/th08Parser.h"
#include "core/th09Parser.h"
#include "core/th095Parser.h"
#include "core/th10Parser.h"
#include "core/th11Parser.h"
#include "core/th12Parser.h"
#include "core/th125Parser.h"
#include "core/th128Parser.h"
#include "core/th13Parser.h"
#include "core/th14Parser.h"
#include "core/th143Parser.h"
#include "core/th15Parser.h"
#include "core/th16Parser.h"
#include "core/th165Parser.h"
#include "core/th17Parser.h"
#include "core/th18Parser.h"
#include "core/th20Parser.h"

namespace {
    // th13とth14はマジックが同じ"t13r"なので、ユーザーデータの
    // タイトル文字列(Shift-JIS)で判別する
    bool containsBytes(const std::vector<uint8_t>& file, const uint8_t* needle, size_t needleSize) {
        if (file.size() < needleSize) return false;
        for (size_t i = 0; i + needleSize <= file.size(); ++i) {
            if (std::memcmp(file.data() + i, needle, needleSize) == 0) return true;
        }
        return false;
    }

    bool isTh14(const std::vector<uint8_t>& file) {
        static const uint8_t kishinjou[] = {0x93, 0x8C, 0x95, 0xFB, 0x8B, 0x50, 0x90, 0x6A, 0x8F, 0xE9}; // 東方輝針城
        return containsBytes(file, kishinjou, sizeof(kishinjou));
    }
} // namespace

ParseResult parseReplay(const std::vector<uint8_t>& file) {
    if (file.size() >= 5 && std::memcmp(file.data(), "T6RP", 4) == 0 && file[0x04] == 0x0F) return parseTh06nc(file);
    if (file.size() >= 4 && std::memcmp(file.data(), "T6RP", 4) == 0) return parseTh06(file);
    if (file.size() >= 4 && std::memcmp(file.data(), "T7RP", 4) == 0) return parseTh07(file);
    if (file.size() >= 4 && std::memcmp(file.data(), "T8RP", 4) == 0) return parseTh08(file);
    if (file.size() >= 4 && std::memcmp(file.data(), "T9RP", 4) == 0) return parseTh09(file);
    if (file.size() >= 4 && std::memcmp(file.data(), "t95r", 4) == 0) return parseTh095(file);
    if (file.size() >= 4 && std::memcmp(file.data(), "t10r", 4) == 0) return parseTh10(file);
    if (file.size() >= 4 && std::memcmp(file.data(), "t11r", 4) == 0) return parseTh11(file);
    if (file.size() >= 4 && std::memcmp(file.data(), "t12r", 4) == 0) return parseTh12(file);
    if (file.size() >= 4 && std::memcmp(file.data(), "t125", 4) == 0) return parseTh125(file);
    if (file.size() >= 4 && std::memcmp(file.data(), "128r", 4) == 0) return parseTh128(file);
    if (file.size() >= 4 && std::memcmp(file.data(), "t143", 4) == 0) return parseTh143(file);
    if (file.size() >= 4 && std::memcmp(file.data(), "t15r", 4) == 0) return parseTh15(file);
    if (file.size() >= 4 && std::memcmp(file.data(), "t16r", 4) == 0) return parseTh16(file);
    if (file.size() >= 4 && std::memcmp(file.data(), "t156", 4) == 0) return parseTh165(file);
    if (file.size() >= 4 && std::memcmp(file.data(), "t17r", 4) == 0) return parseTh17(file);
    if (file.size() >= 4 && std::memcmp(file.data(), "t18r", 4) == 0) return parseTh18(file);
    if (file.size() >= 4 && std::memcmp(file.data(), "t20r", 4) == 0) return parseTh20(file);
    if (file.size() >= 4 && std::memcmp(file.data(), "t13r", 4) == 0) {
        return isTh14(file) ? parseTh14(file) : parseTh13(file);
    }
    ParseResult r;
    r.error = "対応しているリプレイではありません(東方紅魔郷・New Classic T6RP / 東方妖々夢 T7RP / 東方永夜抄 T8RP / 東方花映塚 T9RP / 東方文花帖 t95r / 東方風神録 t10r / 東方地霊殿 t11r / 東方星蓮船 t12r / ダブルスポイラー t125 / 妖精大戦争 128r / 東方神霊廟・東方輝針城 t13r / 弾幕アマノジャク t143 / 東方紺珠伝 t15r / 東方天空璋 t16r / 秘封ナイトメアダイアリー t156 / 東方鬼形獣 t17r / 東方虹龍洞 t18r / 東方錦上京 t20r のみ)";
    return r;
}
