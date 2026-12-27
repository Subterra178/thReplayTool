#include "core/th16Parser.h"
#include <algorithm>
#include <cstring>
#include "core/decode.h"
#include "core/replayMeta.h"
#include "core/sjis.h"

// 東方天空璋(t16r)の形式。thrpy-parserのparse16 / Th16構造定義と、
// 実リプレイ2件(霊夢 Normal 6ステージ / 文 Extra)で確認した。
//
// ファイル:
//   0x00 char magic[4] = "t16r"
//   0x0C u32 userOffset (ユーザーデータの位置)
//   0x1C u32 compSize (暗号化データの大きさ)
//   0x20 u32 decompSize (展開後の大きさ)
//   0x24 暗号化データ(compSizeバイト)
//   userOffset以降: ユーザーデータ("USER"チャンク列)
// 復号: decryptData(0x400, 0x5C, 0xE1, reset) -> decryptData(0x100, 0x7D, 0x3A)
//       -> unlzss (th13以降共通)
//
// 展開後のヘッダ(0xA0バイト):
//   0x00 char name[12]
//   0x0C u64 timestamp
//   0x14 u32 score (最終スコア(記録値は表示の1/10))
//   0x7C f32 slowdown (処理落ち率%)
//   0x80 u32 stageCount
//   0x84 u32 shot (0:霊夢 1:チルノ 2:文 3:魔理沙。霊夢・文は実サンプル確認)
//   0x8C u32 difficulty (0:Easy 1:Normal 2:Hard 3:Lunatic 4:Extra)
//   0x98 i32 spellPracticeId (-1:通常、それ以外はスペルプラクティスのスペルIDと推定。
//        実サンプルはどちらも-1で未確認)
//   0x9C u32 season (1:春 2:夏 3:秋 4:冬と推定。実サンプルは2と4)
//
// ステージ(ヘッダ0x294バイト。ステージ数だけ繰り返す):
//   0x00 u16 stageNum (Extraは7)
//   0x02 u16 seed
//   0x04 u32 frameCount
//   0x08 u32 size (入力レコード列 + 記録FPS列のバイト数)
//   0x34 u32 score (ステージ開始時のスコア(記録値は表示の1/10))
//   0x44 u32 graze (開始時のグレイズ累計)
//   0x5C u32 piv (開始時の得点アイテムの価値。表示値はtrunc(raw/1000)*10)
//   0x68 u32 power (開始時のパワー。100〜400で1.00〜4.00)
//   0x78 u32 lives / 0x7C u32 lifePieces / 0x84 u32 bombs / 0x88 u32 bombPieces
//   0x294 入力レコード列。各6バイト: held u16, pressed u16, released u16。
//        その後に記録FPS列(30フレームごとに1バイト)が続く
// キービット: Shot 0x1 / Bomb 0x2 / Focus 0x8 / Up 0x10 / Down 0x20 /
//             Left 0x40 / Right 0x80 / Key 0x100 / Skip 0x200 / Key 0x400 /
//             Release 0x800 (0x800は季節解放キーと推定。Extraサンプルで
//             69回の短い押し。0x200は会話スキップらしい長押し)
namespace {
    uint32_t readU32(const std::vector<uint8_t>& b, size_t off) {
        return static_cast<uint32_t>(b[off]) | (static_cast<uint32_t>(b[off + 1]) << 8) |
            (static_cast<uint32_t>(b[off + 2]) << 16) | (static_cast<uint32_t>(b[off + 3]) << 24);
    }

    uint16_t readU16(const std::vector<uint8_t>& b, size_t off) {
        return static_cast<uint16_t>(b[off] | (b[off + 1] << 8));
    }

    ParseResult fail(const std::string& message) {
        ParseResult r;
        r.error = message;
        return r;
    }

    constexpr size_t fileHeaderSize = 0x24;
    constexpr size_t firstStageOffset = 0xA0;
    constexpr size_t stageHeaderSize = 0x294;
} // namespace

ParseResult parseTh16(const std::vector<uint8_t>& file) {
    if (file.size() < fileHeaderSize) return fail("ファイルが小さすぎます");
    if (std::memcmp(file.data(), "t16r", 4) != 0) return fail("th16のリプレイではありません(t16rが見つかりません)");

    const uint32_t userOffset = readU32(file, 0x0C);
    const uint32_t compSize = readU32(file, 0x1C);
    const uint32_t decompSize = readU32(file, 0x20);
    if (compSize > file.size() - fileHeaderSize) {
        return fail("圧縮データの範囲がファイルを超えています");
    }
    if (decompSize > 64u * 1024 * 1024) return fail("展開後の大きさが大きすぎます");

    const std::vector<uint8_t> enc(file.begin() + fileHeaderSize,
                                   file.begin() + fileHeaderSize + compSize);
    const std::vector<uint8_t> stage1 = decryptData(enc, 0x400, 0x5C, 0xE1, true);
    const std::vector<uint8_t> stage2 = decryptData(stage1, 0x100, 0x7D, 0x3A, false);
    const std::vector<uint8_t> data = unlzss(stage2, decompSize);
    if (data.size() < firstStageOffset + stageHeaderSize) return fail("展開後のデータが小さすぎます");

    std::vector<std::string> sharedWarnings;
    if (data.size() != decompSize) {
        sharedWarnings.push_back("展開後サイズがヘッダの申告値と一致しません(" +
            std::to_string(data.size()) + " / " + std::to_string(decompSize) + ")");
    }

    ReplayHeaderInfo header;
    header.timestamp = readU32(data, 0x0C); // u64の下位32ビット
    header.stageCount = static_cast<int>(readU32(data, 0x80));
    header.charaIndex = static_cast<int>(readU32(data, 0x84));
    header.shotType = static_cast<int>(readU32(data, 0x9C) - 1u); // 季節(1:春〜4:冬と推定)
    header.difficulty = static_cast<int>(readU32(data, 0x8C));
    header.spellPracticeId = static_cast<int32_t>(readU32(data, 0x98));
    const uint64_t finalScore = static_cast<uint64_t>(readU32(data, 0x14)) * 10; // 記録値は表示スコアの1/10

    // ユーザーデータ("USER"チャンク列)
    std::string userText;
    std::string userInfo;
    if (userOffset < file.size()) {
        userText.assign(file.begin() + userOffset, file.end());
        size_t pos = userOffset;
        while (pos + 8 <= file.size() && std::memcmp(&file[pos], "USER", 4) == 0) {
            size_t size = readU32(file, pos + 4);
            if (size < 8 || size > file.size() - pos) size = file.size() - pos;
            size_t bodyStart = pos + 8;
            const size_t bodyEnd = pos + size;
            const bool isPrac = bodyEnd - bodyStart >= 4 && std::memcmp(&file[bodyStart], "PRAC", 4) == 0;
            if (!isPrac && bodyEnd - bodyStart >= 4) bodyStart += 4;
            std::string raw(file.begin() + static_cast<std::ptrdiff_t>(bodyStart),
                            file.begin() + static_cast<std::ptrdiff_t>(bodyEnd));
            while (!raw.empty() && raw.back() == '\0') raw.pop_back();
            if (!raw.empty()) {
                std::string cleaned;
                for (char c : sjisToUtf8(raw)) if (c != '\r' && c != '\0') cleaned.push_back(c);
                userInfo += cleaned;
                if (userInfo.empty() || userInfo.back() != '\n') userInfo += '\n';
            }
            pos += size;
        }
    }

    if (userInfo.find("\nPRAC{") == std::string::npos) userInfo += extractThpracLine(file);

    ParseResult r;
    size_t pos = firstStageOffset;
    while (pos + stageHeaderSize <= data.size()) {
        const uint16_t stageNumber = readU16(data, pos);
        const uint32_t frameCount = readU32(data, pos + 4);
        const uint32_t sizeField = readU32(data, pos + 8);
        const size_t fpsCount = (static_cast<size_t>(frameCount) + 29) / 30;
        const uint64_t expected = static_cast<uint64_t>(frameCount) * 6 + fpsCount;
        const size_t inputStart = pos + stageHeaderSize;
        if (sizeField != expected || inputStart + expected > data.size()) {
            sharedWarnings.push_back("ステージ " + std::to_string(r.stages.size() + 1) +
                " の大きさがヘッダの値と合いません。ここから先は読み込みません");
            break;
        }

        ReplayData d;
        d.gameId = "th16";
        d.score = finalScore;
        d.stageNumber = stageNumber;
        d.header = header;
        d.userText = userText;
        d.userInfo = userInfo;
        d.hasStageStartState = true;
        d.startScore = static_cast<uint64_t>(readU32(data, pos + 0x34)) * 10;
        d.startPiv = static_cast<int>(readU32(data, pos + 0x5C) / 1000) * 10;
        d.startPower = static_cast<int>(readU32(data, pos + 0x68)); // 100〜400
        d.startLives = static_cast<int>(readU32(data, pos + 0x78));
        d.startLifePieces = static_cast<int>(readU32(data, pos + 0x7C));
        d.startBombs = static_cast<int>(readU32(data, pos + 0x84));
        d.startBombPieces = static_cast<int>(readU32(data, pos + 0x88));
        d.startGraze = static_cast<int>(readU32(data, pos + 0x44));

        d.frames.resize(frameCount);
        for (uint32_t i = 0; i < frameCount; ++i) {
            const size_t off = inputStart + static_cast<size_t>(i) * 6;
            FrameInput& f = d.frames[i];
            f.held = readU16(data, off);
            f.pressed = readU16(data, off + 2);
            f.released = readU16(data, off + 4);
        }
        const size_t fpsStart = inputStart + static_cast<size_t>(frameCount) * 6;
        d.fpsSamples.assign(data.begin() + static_cast<std::ptrdiff_t>(fpsStart),
                            data.begin() + static_cast<std::ptrdiff_t>(fpsStart + fpsCount));
        r.stages.push_back(std::move(d));
        pos = inputStart + static_cast<size_t>(expected);
    }
    if (r.stages.empty()) return fail("ステージのデータを読み込めませんでした");
    for (ReplayData& d : r.stages) d.warnings.insert(d.warnings.end(), sharedWarnings.begin(), sharedWarnings.end());
    r.ok = true;
    return r;
}
