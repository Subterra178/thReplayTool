#include "core/th06Parser.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>
#include "core/replayMeta.h"
#include "core/sjis.h"

// 東方紅魔郷(T6RP)の形式。解析済みソース https://github.com/GensokyoClub/th06 の
// src/ReplayData.hpp / src/ReplayManager.cpp / src/Global.hpp に基づく。
//
// ヘッダ(0x50バイト):
//   0x00 char magic[4] = "T6RP"
//   0x04 u16 version (1.00/1.01: 0x0100, 1.02以降: 0x0102)
//   0x06 u8 shottypeId (0:霊夢A 1:霊夢B 2:魔理沙A 3:魔理沙B)
//   0x07 u8 difficulty (0:Easy 1:Normal 2:Hard 3:Lunatic 4:Extra)
//   0x08 u32 checksum = 0x3f000318 + 復号後の0x0E以降の全バイトの和
//   0x0C u8 rngValue1, 0x0D u8 rngValue2 (未使用)
//   0x0E i8 key (難読化の鍵。ここ自体は平文)
//   0x0F i8 rngValue3 (ここからファイル末尾まで難読化されている)
//   0x10 char date[9] ("MM/DD/YY")
//   0x19 char name[9]
//   0x22 padding[2]
//   0x24 i32 score (最終スコア)
//   0x28 f32 slowdownRate2, 0x2C f32 slowdownRate, 0x30 f32 slowdownRate3
//        (slowdownRateが本体で、他は +1.12 / +2.34 した値。100.0で処理落ちなし)
//   0x34 u32 stageOffsets[7] (各ステージのファイル先頭からの位置。無いステージは0)
// 難読化: 0x0F以降のi番目のバイトに key + 7*i を足してあるので、引いて戻す。
//
// ステージ:
//   0x00 i32 score (そのステージを終えた時点のスコア)
//   0x04 i16 randomSeed, 0x06 i16 pointItemsCollected
//   0x08 u8 power, 0x09 i8 livesRemaining, 0x0A i8 bombsRemaining
//   0x0B u8 rank, 0x0C i8 fullPowerScoreIdx, 0x0D padding[3]
//   0x10 入力レコード列。各8バイト: i32 frameNum, u16 inputKey, padding[2]
//        入力が変わったフレームだけ記録される(先頭は frame 0, key 0)。
//        最終ステージだけ末尾に {終了フレーム, 0} と {9999999, 0} が付く。
//        それ以外のステージは終了フレームが記録されていない。
// キービット: Shot 0x1 / Bomb 0x2 / Focus 0x4 / Up 0x10 / Down 0x20 /
//             Left 0x40 / Right 0x80 / Skip 0x100

namespace {
    uint32_t readU32(const std::vector<uint8_t>& b, size_t off) {
        return static_cast<uint32_t>(b[off]) | (static_cast<uint32_t>(b[off + 1]) << 8) |
            (static_cast<uint32_t>(b[off + 2]) << 16) | (static_cast<uint32_t>(b[off + 3]) << 24);
    }

    uint16_t readU16(const std::vector<uint8_t>& b, size_t off) {
        return static_cast<uint16_t>(b[off] | (b[off + 1] << 8));
    }

    int32_t readI32(const std::vector<uint8_t>& b, size_t off) {
        return static_cast<int32_t>(readU32(b, off));
    }

    float readF32(const std::vector<uint8_t>& b, size_t off) {
        const uint32_t bits = readU32(b, off);
        float v = 0.0f;
        std::memcpy(&v, &bits, sizeof(v));
        return v;
    }

    std::string readFixedString(const std::vector<uint8_t>& b, size_t off, size_t len) {
        std::string s;
        for (size_t i = 0; i < len && b[off + i] != 0; ++i) s.push_back(static_cast<char>(b[off + i]));
        while (!s.empty() && s.back() == ' ') s.pop_back();
        return s;
    }

    ParseResult fail(const std::string& message) {
        ParseResult r;
        r.error = message;
        return r;
    }

    constexpr size_t headerSize = 0x50;
    constexpr size_t stageHeaderSize = 0x10;
    constexpr int32_t endSentinelFrame = 9999999;
    constexpr uint16_t capturedKeyMask = 0x1F7; // Shot|Bomb|Focus|方向|Skip
    constexpr int32_t maxStageFrames = 2000000; // 壊れたファイルで巨大確保しないための上限
} // namespace

ParseResult parseTh06(const std::vector<uint8_t>& file) {
    if (file.size() < headerSize) return fail("ファイルが小さすぎます");
    if (std::memcmp(file.data(), "T6RP", 4) != 0) return fail("th06のリプレイではありません(T6RPが見つかりません)");

    const uint16_t version = readU16(file, 0x04);
    if (version >= 0x010B) {
        char buf[160];
        std::snprintf(buf, sizeof(buf),
                      "東方紅魔郷 New Classic形式と思われるリプレイです(version 0x%04X)。こちらは未対応です", version);
        return fail(buf);
    }

    std::vector<std::string> sharedWarnings;
    if (version != 0x0100 && version != 0x0102) {
        char buf[128];
        std::snprintf(buf, sizeof(buf), "知らないバージョンです(0x%04X)。1.02形式として読みます", version);
        sharedWarnings.push_back(buf);
    }

    // 難読化を解く(0x0F以降)
    std::vector<uint8_t> data = file;
    const uint8_t key = file[0x0E];
    uint8_t obfOffset = key;
    for (size_t i = 0x0F; i < data.size(); ++i) {
        data[i] = static_cast<uint8_t>(data[i] - obfOffset);
        obfOffset = static_cast<uint8_t>(obfOffset + 7);
    }

    uint32_t checksum = 0x3f000318u;
    for (size_t i = 0x0E; i < data.size(); ++i) checksum += data[i];
    if (checksum != readU32(file, 0x08)) {
        sharedWarnings.push_back("チェックサムが一致しません。ファイルが壊れているか、書き換えられています");
    }

    const int shottypeId = data[0x06];
    const int difficulty = data[0x07];
    if (shottypeId > 3) sharedWarnings.push_back("機体の値が範囲外です(" + std::to_string(shottypeId) + ")");
    if (difficulty > 4) sharedWarnings.push_back("難易度の値が範囲外です(" + std::to_string(difficulty) + ")");

    const std::string date = readFixedString(data, 0x10, 9);
    const std::string name = sjisToUtf8(readFixedString(data, 0x19, 9));
    const uint32_t finalScore = readU32(data, 0x24);
    const float slowdownRate = readF32(data, 0x2C);
    if (!std::isfinite(slowdownRate) || slowdownRate < 0.0f || slowdownRate > 200.0f) {
        sharedWarnings.push_back("処理落ち率の値がおかしいです");
    }

    uint32_t stageOffsets[7];
    int presentCount = 0;
    int lastPresent = -1;
    for (int i = 0; i < 7; ++i) {
        stageOffsets[i] = readU32(data, 0x34 + static_cast<size_t>(i) * 4);
        if (stageOffsets[i] != 0) {
            ++presentCount;
            lastPresent = i;
        }
    }
    if (presentCount == 0) return fail("ひゅい!?ステージのデータを読み込めませんでした");
    for (int i = 1; i < 7; ++i) {
        if (stageOffsets[i] != 0 && stageOffsets[i - 1] != 0 && stageOffsets[i] <= stageOffsets[i - 1]) {
            sharedWarnings.push_back("ステージの並び順がおかしいです");
            break;
        }
    }

    // th12のユーザーデータと同じ書式のテキストを作っておくと、
    // 既存のメタ情報表示(parseReplayMeta)がそのまま使える
    static const char* charaRaw[] = {"ReimuA", "ReimuB", "MarisaA", "MarisaB"};
    std::string userInfo = "東方紅魔郷 〜 the Embodiment of Scarlet Devil.\n";
    {
        char buf[128];
        if (version == 0x0100) std::snprintf(buf, sizeof(buf), "Version 1.00/1.01 (0x%04X)\n", version);
        else if (version == 0x0102) std::snprintf(buf, sizeof(buf), "Version 1.02 (0x%04X)\n", version);
        else std::snprintf(buf, sizeof(buf), "Version 0x%04X\n", version);
        userInfo += buf;
    }
    userInfo += "Name " + name + "\n";
    userInfo += "Date " + date + "\n";
    userInfo += std::string("Chara ") + (shottypeId <= 3 ? charaRaw[shottypeId] : "?") + "\n";
    userInfo += "Rank " + difficultyName(difficulty) + "\n";
    userInfo += lastPresent == 6 ? "Extra Stage\n" : "Stage " + std::to_string(lastPresent + 1) + "\n";
    userInfo += "Score " + std::to_string(finalScore) + "\n";
    {
        char buf[128];
        std::snprintf(buf, sizeof(buf), "Slow Rate %.2f%% (100%%で処理落ちなし)\n",
                      static_cast<double>(slowdownRate));
        userInfo += buf;
    }

    ReplayHeaderInfo header;
    header.stageCount = presentCount;
    header.charaIndex = shottypeId <= 3 ? shottypeId / 2 : -1;
    header.shotType = shottypeId <= 3 ? shottypeId % 2 : -1;
    header.difficulty = difficulty;

    ParseResult r;
    bool hasEndScore[7] = {};
    uint32_t endScores[7] = {};
    for (int stage = 0; stage < 7; ++stage) {
        const uint32_t offset = stageOffsets[stage];
        if (offset == 0) continue;
        const std::string stageLabel = stage == 6 ? "Extra" : std::to_string(stage + 1);
        if (offset < headerSize || static_cast<size_t>(offset) + stageHeaderSize > data.size()) {
            sharedWarnings.push_back("ステージ" + stageLabel + "の位置がファイルの範囲外です。読み飛ばします");
            continue;
        }
        // ステージの終わりは次のステージの開始位置(無ければファイル末尾)
        size_t stageEnd = data.size();
        for (int i = 0; i < 7; ++i) {
            if (stageOffsets[i] > offset) stageEnd = std::min<size_t>(stageEnd, stageOffsets[i]);
        }

        ReplayData d;
        d.gameId = "th06";
        d.score = finalScore;
        d.stageNumber = stage + 1;
        d.header = header;
        if (userInfo.find("\nPRAC{") == std::string::npos) userInfo += extractThpracLine(file);
        d.userInfo = userInfo;
        d.hasEndScore = true;
        d.endScore = readU32(data, offset);
        // 開始スコアは前ステージ終了時のスコア(ゲーム本体の再生時と同じ)
        d.startScore = (stage > 0 && hasEndScore[stage - 1]) ? endScores[stage - 1] : 0;
        hasEndScore[stage] = true;
        endScores[stage] = d.endScore;
        d.hasStageStartState = true;
        d.startPointItems = static_cast<int16_t>(readU16(data, offset + 0x06));
        d.startPower = data[offset + 0x08];
        d.startLives = static_cast<int8_t>(data[offset + 0x09]);
        d.startBombs = static_cast<int8_t>(data[offset + 0x0A]);
        d.startRank = data[offset + 0x0B];

        // 入力レコード列を読む
        std::vector<std::pair<int32_t, uint16_t>> records;
        bool foundSentinel = false;
        size_t unknownKeyRecords = 0;
        const size_t recordStart = static_cast<size_t>(offset) + stageHeaderSize;
        size_t pos = recordStart;
        for (; pos + 8 <= stageEnd; pos += 8) {
            const int32_t frameNum = readI32(data, pos);
            const uint16_t inputKey = readU16(data, pos + 4);
            if (frameNum == endSentinelFrame) {
                foundSentinel = true;
                pos += 8;
                break;
            }
            if (frameNum < 0 || frameNum > maxStageFrames) {
                d.warnings.push_back("ステージ" + stageLabel + "の入力レコードのフレーム番号がおかしいです(" +
                                     std::to_string(frameNum) + ")。ここから先は読み込みません");
                break;
            }
            if (!records.empty() && frameNum <= records.back().first) {
                d.warnings.push_back("ステージ" + stageLabel +
                                     "の入力レコードのフレーム番号が増えていません。ここから先は読み込みません");
                break;
            }
            if (inputKey & ~capturedKeyMask) ++unknownKeyRecords;
            records.push_back({frameNum, inputKey});
        }
        if (foundSentinel && stageEnd - pos > 16) {
            // ゲームは終了マーカーの後に終了レコードと終了マーカーをもう一度書き出す。
            // それ以上は未解析(実リプレイで確認)
            d.warnings.push_back("ステージ" + stageLabel + "の終了マーカーの後に未解析データが " +
                                 std::to_string(stageEnd - pos - 16) + " バイトあります");
        }
        if (unknownKeyRecords > 0) {
            d.warnings.push_back("ステージ" + stageLabel + "に記録対象外のキービットを含むレコードが " +
                                 std::to_string(unknownKeyRecords) + " 個あります");
        }
        if (records.empty()) {
            d.warnings.push_back("ステージ" + stageLabel + "の入力レコードがありません");
            r.stages.push_back(std::move(d));
            continue;
        }
        if (records.front().first != 0 || records.front().second != 0) {
            d.warnings.push_back("ステージ" + stageLabel + "の先頭レコードが frame 0 / key 0 ではありません");
        }

        int32_t frameCount = 0;
        if (foundSentinel) {
            // 終了マーカーの直前が {終了フレーム, 0}
            frameCount = records.back().first;
            if (records.back().second != 0) {
                d.warnings.push_back("ステージ" + stageLabel + "の終了レコードのキーが0ではありません");
            }
            records.pop_back();
            d.frameCountExact = true;
        }
        else {
            frameCount = records.back().first + 1;
            d.frameCountExact = false;
            if (stage == lastPresent) {
                d.warnings.push_back(
                    "最終ステージなのに終了マーカーがありません。フレーム数は最後に入力が変わったフレームまでの値です");
            }
            else {
                d.warnings.push_back(
                    "最終ステージ以外は終了フレームが記録されていないため、フレーム数は最後に入力が変わった"
                    "フレームまでの値です(実際はこれ以上あります)");
            }
        }

        // 変化点だけの記録をフレームごとの入力に展開する
        d.frames.resize(static_cast<size_t>(std::max<int32_t>(frameCount, 0)));
        size_t rec = 0;
        uint16_t held = 0;
        uint16_t prevHeld = 0;
        for (int32_t i = 0; i < frameCount; ++i) {
            while (rec < records.size() && records[rec].first <= i) {
                held = records[rec].second;
                ++rec;
            }
            FrameInput& f = d.frames[static_cast<size_t>(i)];
            f.held = held;
            f.pressed = static_cast<uint16_t>(held & ~prevHeld);
            f.released = static_cast<uint16_t>(prevHeld & ~held);
            prevHeld = held;
        }
        r.stages.push_back(std::move(d));
    }
    if (r.stages.empty()) return fail("ひゅい!?ステージのデータを読み込めませんでした");
    for (ReplayData& d : r.stages) d.warnings.insert(d.warnings.end(), sharedWarnings.begin(), sharedWarnings.end());
    r.ok = true;
    return r;
}
