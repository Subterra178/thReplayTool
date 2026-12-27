#include "core/th06ncParser.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>
#include "core/replayMeta.h"
#include "core/sjis.h"

// 東方紅魔郷 New Classic(T6RP)の形式。東方スコア記録wikiから取得した
// 実リプレイ3件(Easy霊符 / Normal霊符 / Extra恋符)で確認した。
// 形式の意味は thrpy-parser(Apache-2.0)の parse06nc / Th06nc 定義を
// 参照した(コードはコピーしていない)。
//
// ヘッダ(0x78バイト):
//   0x00 char magic[4] = "T6RP"
//   0x04 u8 version = 0x0F (New Classicの目印)
//   0x05 u8 (1)
//   0x06 u8 mode (0:標準モードと推定)
//   0x07 u8 shottypeId (0:霊夢A 1:霊夢B 2:魔理沙A 3:魔理沙B)
//   0x08 u8 difficulty (0:Easy 1:Normal 2:Hard 3:Lunatic 4:Extra)
//   0x0C u32 checksum (検証方法は未確認)
//   0x10 u32 (未解析)
//   0x14 char date[9] ("MM/DD/YY")
//   0x1D char name[9]
//   0x28 u64 score (最終スコアそのまま)
//   0x30 f32 slowdownRate2, 0x34 f32 slowdownRate, 0x38 f32 slowdownRate3
//        (原作と同じ並びと推定)
//   0x40 u64 stageOffsets[7] (各ステージの位置。無いステージは0)
// 難読化: 0x10以降のi番目のバイトに key + 7*i を足してあるので、引いて戻す。
//         keyは復号後の0x1Cが0になることから逆算する(thrpy-parserと同じ方法)。
//
// ステージ:
//   0x00 u64 score (そのステージを終えた時点のスコア)
//   0x08 u16 seed, 0x0A u16 pointItemsCollectedと推定
//   0x0C u8 power, 0x0D i8 livesRemaining, 0x0E i8 bombsRemaining
//   0x14 入力レコード列。各12バイト: i32 frameNum, u32 inputKey, u32 prevInputKey
//        入力が変わったフレームだけ記録される。原作と違い全ステージの
//        末尾に {終了フレーム, 0} と {9999999, 0} が付く(実サンプルで確認)。
// キービット: Shot 0x1 / Bomb 0x2 / Focus 0x4 / Skip 0x8* / Up 0x10 /
//             Down 0x20 / Left 0x40 / Right 0x80 / Key 0x100* / Key 0x200*
//             (0x100はShotと、0x200はBombと常に同時に立つ。0x8は稀)
namespace {
    uint32_t readU32(const std::vector<uint8_t>& b, size_t off) {
        return static_cast<uint32_t>(b[off]) | (static_cast<uint32_t>(b[off + 1]) << 8) |
            (static_cast<uint32_t>(b[off + 2]) << 16) | (static_cast<uint32_t>(b[off + 3]) << 24);
    }

    uint16_t readU16(const std::vector<uint8_t>& b, size_t off) {
        return static_cast<uint16_t>(b[off] | (b[off + 1] << 8));
    }

    uint64_t readU64(const std::vector<uint8_t>& b, size_t off) {
        return static_cast<uint64_t>(readU32(b, off)) |
            (static_cast<uint64_t>(readU32(b, off + 4)) << 32);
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

    constexpr size_t headerSize = 0x78;
    constexpr size_t stageHeaderSize = 0x14;
    constexpr int32_t endSentinelFrame = 9999999;
    constexpr uint16_t capturedKeyMask = 0x3FF; // Shot|Bomb|Focus|Skip?|方向|0x100|0x200
    constexpr int32_t maxStageFrames = 2000000; // 壊れたファイルで巨大確保しないための上限
} // namespace

ParseResult parseTh06nc(const std::vector<uint8_t>& file) {
    if (file.size() < headerSize) return fail("ファイルが小さすぎます");
    if (std::memcmp(file.data(), "T6RP", 4) != 0) return fail("th06のリプレイではありません(T6RPが見つかりません)");

    if (file[0x04] != 0x0F) {
        return fail("東方紅魔郷 New Classic形式のリプレイではありません");
    }

    std::vector<std::string> sharedWarnings;

    // 難読化を解く(0x10以降)。keyは復号後の0x1Cが0になることから逆算する
    std::vector<uint8_t> data = file;
    const uint8_t key = static_cast<uint8_t>(file[0x1C] + (16 - 0x1C) * 7);
    uint8_t obfOffset = key;
    for (size_t i = 0x10; i < data.size(); ++i) {
        data[i] = static_cast<uint8_t>(data[i] - obfOffset);
        obfOffset = static_cast<uint8_t>(obfOffset + 7);
    }

    const int mode = data[0x06];
    const int shottypeId = data[0x07];
    const int difficulty = data[0x08];
    if (shottypeId > 3) sharedWarnings.push_back("機体の値が範囲外です(" + std::to_string(shottypeId) + ")");
    if (difficulty > 4) sharedWarnings.push_back("難易度の値が範囲外です(" + std::to_string(difficulty) + ")");

    const std::string date = readFixedString(data, 0x14, 9);
    const std::string name = sjisToUtf8(readFixedString(data, 0x1D, 9));
    const uint64_t finalScore = readU64(data, 0x28);
    const float slowdownRate = readF32(data, 0x34);
    if (!std::isfinite(slowdownRate) || slowdownRate < 0.0f || slowdownRate > 200.0f) {
        sharedWarnings.push_back("処理落ち率の値がおかしいです");
    }

    uint64_t stageOffsets[7];
    int presentCount = 0;
    int lastPresent = -1;
    for (int i = 0; i < 7; ++i) {
        stageOffsets[i] = readU64(data, 0x40 + static_cast<size_t>(i) * 8);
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
    std::string userInfo = "東方紅魔郷 New Classic 〜 the Embodiment of Scarlet Devil.\n";
    userInfo += "Version New Classic\n";
    userInfo += "Mode " + std::to_string(mode) + (mode == 0 ? " (標準モードと推定)\n" : "\n");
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
    uint64_t endScores[7] = {};
    for (int stage = 0; stage < 7; ++stage) {
        const uint64_t offset = stageOffsets[stage];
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
        d.gameId = "th06nc";
        d.score = finalScore;
        d.stageNumber = stage + 1;
        d.header = header;
        if (userInfo.find("\nPRAC{") == std::string::npos) userInfo += extractThpracLine(file);
        d.userInfo = userInfo;
        d.hasEndScore = true;
        d.endScore = readU64(data, static_cast<size_t>(offset));
        // 開始スコアは前ステージ終了時のスコア(ゲーム本体の再生時と同じ)
        d.startScore = (stage > 0 && hasEndScore[stage - 1]) ? endScores[stage - 1] : 0;
        hasEndScore[stage] = true;
        endScores[stage] = d.endScore;
        d.hasStageStartState = true;
        d.startPointItems = static_cast<int16_t>(readU16(data, static_cast<size_t>(offset) + 0x0A));
        d.startPower = data[static_cast<size_t>(offset) + 0x0C];
        d.startLives = static_cast<int8_t>(data[static_cast<size_t>(offset) + 0x0D]);
        d.startBombs = static_cast<int8_t>(data[static_cast<size_t>(offset) + 0x0E]);
        d.startRank = data[static_cast<size_t>(offset) + 0x0F];

        // 入力レコード列を読む
        std::vector<std::pair<int32_t, uint16_t>> records;
        bool foundSentinel = false;
        size_t unknownKeyRecords = 0;
        const size_t recordStart = static_cast<size_t>(offset) + stageHeaderSize;
        size_t pos = recordStart;
        for (; pos + 12 <= stageEnd; pos += 12) {
            const int32_t frameNum = readI32(data, pos);
            const uint16_t inputKey = static_cast<uint16_t>(readU64(data, pos + 4) & 0xFFFF);
            if (frameNum == endSentinelFrame) {
                foundSentinel = true;
                pos += 12;
                break;
            }
            if (frameNum < 0 || frameNum > maxStageFrames) {
                d.warnings.push_back("ステージ" + stageLabel + "の入力レコードのフレーム番号がおかしいです(" +
                                     std::to_string(frameNum) + ")。ここから先は読み込みません");
                break;
            }
            if (!records.empty() && frameNum < records.back().first) {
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
