#include "core/th07Parser.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>
#include "core/decode.h"
#include "core/replayMeta.h"
#include "core/sjis.h"

// 東方妖々夢(T7RP)の形式。
// 難読化とLZSSの手順は threp の th07decode、ヘッダ・ステージの並びは
// thrpy-parser の parse07 / Th07 の構造定義に基づき、実リプレイ2件
// (通常6ステージ / Extraのみ)で各フィールドの意味を確認した。
//
// ファイル:
//   0x00 char magic[4] = "T7RP"
//   0x04 u16 version (1.00bでは 0x1100)
//   0x06 u16 unknown (0x003E)
//   0x08 u32 checksum = 0x3f000318 + 復号後の0x0D以降の全バイトの和
//   0x0C u8 unknown, 0x0D u8 key (難読化の鍵。ここ自体は平文)
//   0x0E u16 unknown (ここから難読化されている)
//   0x10 u32 totalSize (展開後の全体の大きさ)
//   0x14 u32 compSize (LZSS圧縮データの大きさ)
//   0x18 u32 decompSize (LZSS展開後の大きさ。totalSize = 0x54 + decompSize)
//   0x1C u32 stageOffsets[7] (展開後のデータ内での位置。無いステージは0)
//   0x38 u32 fpsOffsets[7] (各ステージの記録FPS列の位置。無いステージは0)
//   0x54 LZSS圧縮データ。展開すると下のヘッダ以降が続く
// 難読化: 0x10以降のi番目のバイトに key + 7*i を足してあるので、引いて戻す。
//
// 展開後のヘッダ(0x54から):
//   0x00 u16 unknown
//   0x02 u8 shot (0:霊夢A 1:霊夢B 2:魔理沙A 3:魔理沙B 4:咲夜A 5:咲夜B)
//   0x03 u8 difficulty (0:Easy 1:Normal 2:Hard 3:Lunatic 4:Extra 5:Phantasm)
//   0x04 char date[6] ("MM/DD")
//   0x0A char name[9]
//   0x13 padding[5]
//   0x18 u32 score (最終スコアの1/10)
//   0x1C unknown[0x5C] (スペルカード履歴など)
//   0x78 f32 slowdown (処理落ち率%。0.445なら0.445%)
//   0x7C unknown[0x10]
//   0x8C char version[8] ("0100b"など)
//   (0x94 = 展開後データの0xE8からステージ1が始まるのが普通)
//
// ステージ:
//   0x00 u32 score (そのステージを終えた時点のスコアの1/10)
//   0x04 u32 pointItems (開始時の得点アイテム数)
//   0x08 u32 piv (開始時の得点アイテムの価値)
//   0x0C u32 cherryMax, 0x10 u32 cherry (開始時の桜点)
//   0x14 u32 graze (開始時のグレイズ数)
//   0x18 u32 unknown, 0x1C u32 unknown (次のエクステンドの得点アイテム数?)
//   0x20 u16 randomSeed
//   0x22 u8 power, 0x23 u8 lives, 0x24 u8 bombs, 0x25 u8 rank
//   0x26 padding[2]
//   0x28 入力レコード列。各4バイト: u16 inputKey, u16 events
//        フレームごとに1レコード。後半のu16は入力ではなくイベント列
//        (0x1ボム成立 0x2被弾接触 0x4ミス確定 0x8森羅結界開始
//         0x10結界ブレイク 0x20敵撃破 0x40アイテム取得。0x100は未特定)。
//        記録環境によってイベントが1フレームずれることがあるらしい。
//        先頭フレームのinputKey/eventsにゴミが入っていることがある。
// 記録FPS列: 30フレームごとに1バイトのFPS値がステージ順に並ぶ。
// キービット: Shot 0x1 / Bomb 0x2 / Focus 0x4 / Up 0x10 / Down 0x20 /
//             Left 0x40 / Right 0x80 / Skip 0x100 (th06と同じ)

namespace {
    uint32_t readU32(const std::vector<uint8_t>& b, size_t off) {
        return static_cast<uint32_t>(b[off]) | (static_cast<uint32_t>(b[off + 1]) << 8) |
            (static_cast<uint32_t>(b[off + 2]) << 16) | (static_cast<uint32_t>(b[off + 3]) << 24);
    }

    uint16_t readU16(const std::vector<uint8_t>& b, size_t off) {
        return static_cast<uint16_t>(b[off] | (b[off + 1] << 8));
    }

    float readF32(const std::vector<uint8_t>& b, size_t off) {
        const uint32_t bits = readU32(b, off);
        float v = 0.0f;
        std::memcpy(&v, &bits, sizeof(v));
        return v;
    }

    std::string readFixedString(const std::vector<uint8_t>& b, size_t off, size_t len) {
        std::string s;
        for (size_t i = 0; i < len && off + i < b.size() && b[off + i] != 0; ++i) {
            s.push_back(static_cast<char>(b[off + i]));
        }
        while (!s.empty() && s.back() == ' ') s.pop_back();
        return s;
    }

    ParseResult fail(const std::string& message) {
        ParseResult r;
        r.error = message;
        return r;
    }

    constexpr size_t headerSize = 0x54;
    constexpr size_t stageHeaderSize = 0x28;
    constexpr uint16_t capturedKeyMask = 0x1F7; // Shot|Bomb|Focus|方向|Skip
    constexpr size_t maxStageFrames = 2000000; // 壊れたファイルで巨大確保しないための上限
} // namespace

ParseResult parseTh07(const std::vector<uint8_t>& file) {
    if (file.size() < headerSize) return fail("ファイルが小さすぎます");
    if (std::memcmp(file.data(), "T7RP", 4) != 0) return fail("th07のリプレイではありません(T7RPが見つかりません)");

    // 難読化を解く(0x10以降)
    std::vector<uint8_t> data = file;
    uint8_t obfOffset = file[0x0D];
    for (size_t i = 0x10; i < data.size(); ++i) {
        data[i] = static_cast<uint8_t>(data[i] - obfOffset);
        obfOffset = static_cast<uint8_t>(obfOffset + 7);
    }

    std::vector<std::string> sharedWarnings;
    uint32_t checksum = 0x3f000318u;
    for (size_t i = 0x0D; i < data.size(); ++i) checksum += data[i];
    if (checksum != readU32(file, 0x08)) {
        sharedWarnings.push_back("チェックサムが一致しません。ファイルが壊れているか、書き換えられています");
    }

    const uint32_t compSize = readU32(data, 0x14);
    const uint32_t decompSize = readU32(data, 0x18);
    if (compSize > data.size() - headerSize) return fail("圧縮データの大きさがファイルの範囲外です");
    if (decompSize > 64u * 1024 * 1024) return fail("展開後の大きさが大きすぎます");

    const std::vector<uint8_t> comp(data.begin() + static_cast<std::ptrdiff_t>(headerSize),
                                    data.begin() + static_cast<std::ptrdiff_t>(headerSize + compSize));
    const std::vector<uint8_t> decomp = unlzss(comp, decompSize);
    if (decomp.size() != decompSize) {
        sharedWarnings.push_back("LZSS展開後の大きさがヘッダの値と一致しません");
    }
    if (decomp.size() < 0x94) return fail("展開後のデータが小さすぎます");

    // 展開後の全体像: ヘッダ(0x54) + 展開データ。オフセット類はこの座標系
    std::vector<uint8_t> buf(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(headerSize));
    buf.insert(buf.end(), decomp.begin(), decomp.end());

    const int shot = buf[headerSize + 0x02];
    const int difficulty = buf[headerSize + 0x03];
    if (shot > 5) sharedWarnings.push_back("機体の値が範囲外です(" + std::to_string(shot) + ")");
    if (difficulty > 5) sharedWarnings.push_back("難易度の値が範囲外です(" + std::to_string(difficulty) + ")");

    const std::string date = readFixedString(buf, headerSize + 0x04, 6);
    const std::string name = sjisToUtf8(readFixedString(buf, headerSize + 0x0A, 9));
    const uint32_t finalScore = readU32(buf, headerSize + 0x18) * 10u;
    const float slowdown = readF32(buf, headerSize + 0x78);
    if (!std::isfinite(slowdown) || slowdown < 0.0f || slowdown > 100.0f) {
        sharedWarnings.push_back("処理落ち率の値がおかしいです");
    }
    // バージョン文字列("0100b" -> "1.00b")
    std::string versionText = readFixedString(buf, headerSize + 0x8C, 8);
    if (versionText.size() == 5 && versionText[0] == '0') {
        versionText = versionText.substr(1, 1) + "." + versionText.substr(2);
    }

    uint32_t stageOffsets[7];
    uint32_t fpsOffsets[7];
    int presentCount = 0;
    int lastPresent = -1;
    for (int i = 0; i < 7; ++i) {
        stageOffsets[i] = readU32(buf, 0x1C + static_cast<size_t>(i) * 4);
        fpsOffsets[i] = readU32(buf, 0x38 + static_cast<size_t>(i) * 4);
        if (stageOffsets[i] != 0) {
            ++presentCount;
            lastPresent = i;
        }
    }
    if (presentCount == 0) return fail("ひゅい!?ステージのデータを読み込めませんでした");

    // th12のユーザーデータと同じ書式のテキストを作っておくと、
    // 既存のメタ情報表示(parseReplayMeta)がそのまま使える
    static const char* charaRaw[] = {"ReimuA", "ReimuB", "MarisaA", "MarisaB", "SakuyaA", "SakuyaB"};
    std::string userInfo = "東方妖々夢 〜 Perfect Cherry Blossom.\n";
    userInfo += "Version " + (versionText.empty() ? std::string("?") : versionText) + "\n";
    userInfo += "Name " + name + "\n";
    userInfo += "Date " + date + "\n";
    userInfo += std::string("Chara ") + (shot <= 5 ? charaRaw[shot] : "?") + "\n";
    userInfo += "Rank " + difficultyName(difficulty) + "\n";
    userInfo += lastPresent == 6 ? (difficulty == 5 ? "Phantasm Stage\n" : "Extra Stage\n")
                                 : "Stage " + std::to_string(lastPresent + 1) + "\n";
    userInfo += "Score " + std::to_string(finalScore) + "\n";
    {
        char slowBuf[128];
        std::snprintf(slowBuf, sizeof(slowBuf), "Slow Rate %.3f%%\n", static_cast<double>(slowdown));
        userInfo += slowBuf;
    }

    ReplayHeaderInfo header;
    header.stageCount = presentCount;
    header.charaIndex = shot <= 5 ? shot / 2 : -1;
    header.shotType = shot <= 5 ? shot % 2 : -1;
    header.difficulty = difficulty;

    ParseResult r;
    bool hasEndScore[7] = {};
    uint32_t endScores[7] = {};
    for (int stage = 0; stage < 7; ++stage) {
        const uint32_t offset = stageOffsets[stage];
        if (offset == 0) continue;
        const std::string label = stage == 6 ? (difficulty == 5 ? "Phantasm" : "Extra")
                                             : std::to_string(stage + 1);
        if (offset < headerSize || static_cast<size_t>(offset) + stageHeaderSize > buf.size()) {
            sharedWarnings.push_back("ステージ" + label + "の位置がデータの範囲外です。読み飛ばします");
            continue;
        }
        // ステージの終わりは次のステージか記録FPS列の開始位置(無ければ末尾)
        size_t stageEnd = buf.size();
        for (int i = 0; i < 7; ++i) {
            if (stageOffsets[i] > offset) stageEnd = std::min<size_t>(stageEnd, stageOffsets[i]);
            if (fpsOffsets[i] > offset) stageEnd = std::min<size_t>(stageEnd, fpsOffsets[i]);
        }

        ReplayData d;
        d.gameId = "th07";
        d.score = finalScore;
        d.stageNumber = stage + 1;
        d.header = header;
        if (userInfo.find("\nPRAC{") == std::string::npos) userInfo += extractThpracLine(file);
        d.userInfo = userInfo;
        d.hasEndScore = true;
        d.endScore = readU32(buf, offset) * 10u;
        // 開始スコアは前ステージ終了時のスコア
        d.startScore = (stage > 0 && hasEndScore[stage - 1]) ? endScores[stage - 1] : 0;
        hasEndScore[stage] = true;
        endScores[stage] = d.endScore;
        d.hasStageStartState = true;
        d.startPointItems = static_cast<int>(readU32(buf, offset + 0x04));
        d.startPiv = static_cast<int>(readU32(buf, offset + 0x08));
        d.startCherryMax = static_cast<int>(readU32(buf, offset + 0x0C));
        d.startCherry = static_cast<int>(readU32(buf, offset + 0x10));
        d.startGraze = static_cast<int>(readU32(buf, offset + 0x14));
        d.startPower = buf[offset + 0x22];
        d.startLives = buf[offset + 0x23];
        d.startBombs = buf[offset + 0x24];
        d.startRank = buf[offset + 0x25];

        // 入力レコード列(フレームごとに4バイト)を読む。
        // 先頭数フレームにゴミが入ることがあるので記録対象のビットだけ残す
        const size_t recordStart = static_cast<size_t>(offset) + stageHeaderSize;
        size_t frameCount = stageEnd > recordStart ? (stageEnd - recordStart) / 4 : 0;
        if (frameCount > maxStageFrames) {
            d.warnings.push_back("ステージ" + label + "のフレーム数が大きすぎます。途中で打ち切ります");
            frameCount = maxStageFrames;
        }
        d.frames.resize(frameCount);
        uint16_t prevHeld = 0;
        for (size_t i = 0; i < frameCount; ++i) {
            const uint16_t held = static_cast<uint16_t>(readU16(buf, recordStart + i * 4) & capturedKeyMask);
            FrameInput& f = d.frames[i];
            f.held = held;
            // 先頭フレームのイベント列は未初期化のゴミが入ることがある
            f.events = i == 0 ? 0 : readU16(buf, recordStart + i * 4 + 2);
            f.pressed = static_cast<uint16_t>(held & ~prevHeld);
            f.released = static_cast<uint16_t>(prevHeld & ~held);
            prevHeld = held;
        }

        // 記録FPS列(30フレームごとに1バイト)
        const uint32_t fpsOffset = fpsOffsets[stage];
        if (fpsOffset != 0 && fpsOffset < buf.size()) {
            size_t fpsEnd = buf.size();
            for (int i = 0; i < 7; ++i) {
                if (fpsOffsets[i] > fpsOffset) fpsEnd = std::min<size_t>(fpsEnd, fpsOffsets[i]);
            }
            d.fpsSamples.assign(buf.begin() + static_cast<std::ptrdiff_t>(fpsOffset),
                                buf.begin() + static_cast<std::ptrdiff_t>(fpsEnd));
        }
        r.stages.push_back(std::move(d));
    }
    if (r.stages.empty()) return fail("ひゅい!?ステージのデータを読み込めませんでした");
    for (ReplayData& d : r.stages) d.warnings.insert(d.warnings.end(), sharedWarnings.begin(), sharedWarnings.end());
    r.ok = true;
    return r;
}
