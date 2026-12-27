#include "core/th08Parser.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>
#include "core/decode.h"
#include "core/replayMeta.h"
#include "core/sjis.h"

// 東方永夜抄(T8RP)の形式。
// 構造は解析済みソース https://github.com/GensokyoClub/th08 の
// src/ReplayManager.hpp / .cpp(ReplayDataHeader / ReplayData /
// StageReplayData、難読化とチェックサム、LZSS展開)に基づき、
// 実リプレイ2件(Easy 4A→6B / Lunatic 4B→6B)で確認した。
//
// ファイル:
//   0x00 char magic[4] = "T8RP"
//   0x04 u16 version (=6)
//   0x06 u16 unknown
//   0x08 u32 unknown
//   0x0C u32 fileSize (ユーザーデータを除いた大きさ)
//   0x10 u32 checksum = 0x3f000318 + 復号後の0x15以降(fileSizeまで)の和
//   0x14 u8 unknown, 0x15 u8 key (難読化の鍵。ここ自体は平文)
//   0x16 u16 unknown
//   0x18 u32 compSize (LZSS圧縮データの大きさ。ここから難読化されている)
//   0x1C u32 decompSize (LZSS展開後の大きさ)
//   0x20 u32 stageOffsets[9] (展開後のデータ内での位置。無いステージは0)
//        枠は 1 / 2 / 3 / 4A / 4B / 5 / 6A / 6B / Extra
//   0x44 u32 fpsOffsets[9] (各ステージの記録FPS列の位置。無いステージは0)
//   0x68 LZSS圧縮データ。展開すると下のヘッダ以降が続く
//   fileSize以降: ユーザーデータ("USER" + 大きさ + 4バイト + SJISテキスト)
// 難読化: 0x18以降のi番目のバイトに key + 7*i を足してあるので、引いて戻す。
//
// 展開後のヘッダ(0x68から):
//   0x00 u8 unknown, 0x01 u8 minorVersion, 0x02 u8 shot, 0x03 u8 difficulty
//        shotは 0:霊夢＆紫 1:魔理沙＆アリス 2:咲夜＆レミリア 3:妖夢＆幽々子
//        4〜11:単体(霊夢/紫/魔理沙/アリス/咲夜/レミリア/妖夢/幽々子)
//   0x04 char date[6] ("MM/DD"), 0x0A char name[8]
//   0x12 u8 unknown, 0x13 u8 isPractice, 0x14 i16 spellcardNumber
//   0x16 char spellcardName[48]
//   0x46 u16 majorVersion, 0x48 u32 score (最終スコアの1/10)
//   0x4C ゲーム設定など
//   0xB0 f32 slowdown (処理落ち率%。0.828なら0.828%)
//   0xB4 i8 clearState
//   0xC6 char exeVersion[6] ("00d"など。1.00dの後半)
//
// ステージ(StageReplayData、0x40バイト):
//   0x00 u32 score (そのステージを終えた時点のスコアの1/10)
//   0x04 i32 pointItems, 0x08 i32 graze (開始時の得点アイテム数・グレイズ数)
//   0x0C i32 pointItemExtends, 0x10 i32 nextExtendThreshold
//   0x14 i32 piv (開始時の得点アイテムの価値)
//   0x18 i16 youkaiGauge (妖怪ゲージ。-10000〜10000、負が人間側)
//   0x1A u16 rngSeed
//   0x1C u8 power, 0x1D u8 lives, 0x1E u8 bombs, 0x1F u8 rank
//   0x20 u8 character, 0x21 u8 unknown, 0x22 u8 clockTime (時刻の値)
//   0x23 unknown[0x1D]
//   0x40 入力レコード列。各2バイト: u16 inputKey。フレームごとに1レコード
// 記録FPS列: 30フレームごとに1バイトのFPS値がステージ順に並ぶ。
// キービット: Shot 0x1 / Bomb 0x2 / Focus 0x4 / Up 0x10 / Down 0x20 /
//             Left 0x40 / Right 0x80 / Skip 0x100 (th06と同じ。
//             解析済みソースのGlobal.hppのTouhouButtonで確定)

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

    constexpr size_t headerSize = 0x68;
    constexpr size_t stageHeaderSize = 0x40;
    constexpr uint16_t capturedKeyMask = 0x1F7; // Shot|Bomb|Focus|方向|Skip
    constexpr size_t maxStageFrames = 2000000; // 壊れたファイルで巨大確保しないための上限
    // ステージ枠の表示名とステージ番号(4A/4Bは4、6A/6Bは6、Extraは7)
    constexpr const char* stageNames[9] = {"1", "2", "3", "4A", "4B", "5", "6A", "6B", "Extra"};
    constexpr int stageNumbers[9] = {1, 2, 3, 4, 4, 5, 6, 6, 7};
} // namespace

ParseResult parseTh08(const std::vector<uint8_t>& file) {
    if (file.size() < headerSize) return fail("ファイルが小さすぎます");
    if (std::memcmp(file.data(), "T8RP", 4) != 0) return fail("th08のリプレイではありません(T8RPが見つかりません)");

    const uint32_t fileSize = readU32(file, 0x0C);
    if (fileSize < headerSize || fileSize > file.size()) return fail("ファイルの大きさの値が範囲外です");

    // 難読化を解く(0x18からfileSizeまで。ユーザーデータは平文)
    std::vector<uint8_t> data = file;
    uint8_t obfOffset = file[0x15];
    for (size_t i = 0x18; i < fileSize; ++i) {
        data[i] = static_cast<uint8_t>(data[i] - obfOffset);
        obfOffset = static_cast<uint8_t>(obfOffset + 7);
    }

    std::vector<std::string> sharedWarnings;
    uint32_t checksum = 0x3f000318u;
    for (size_t i = 0x15; i < fileSize; ++i) checksum += data[i];
    if (checksum != readU32(file, 0x10)) {
        sharedWarnings.push_back("チェックサムが一致しません。ファイルが壊れているか、書き換えられています");
    }

    const uint32_t compSize = readU32(data, 0x18);
    const uint32_t decompSize = readU32(data, 0x1C);
    if (compSize > fileSize - headerSize) return fail("圧縮データの大きさがファイルの範囲外です");
    if (decompSize > 64u * 1024 * 1024) return fail("展開後の大きさが大きすぎます");

    const std::vector<uint8_t> comp(data.begin() + static_cast<std::ptrdiff_t>(headerSize),
                                    data.begin() + static_cast<std::ptrdiff_t>(headerSize + compSize));
    const std::vector<uint8_t> decomp = unlzss(comp, decompSize);
    if (decomp.size() != decompSize) {
        sharedWarnings.push_back("LZSS展開後の大きさがヘッダの値と一致しません");
    }
    if (decomp.size() < 0xCC) return fail("展開後のデータが小さすぎます");

    // 展開後の全体像: ヘッダ(0x68) + 展開データ。オフセット類はこの座標系
    std::vector<uint8_t> buf(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(headerSize));
    buf.insert(buf.end(), decomp.begin(), decomp.end());

    const int shot = buf[headerSize + 0x02];
    const int difficulty = buf[headerSize + 0x03];
    if (shot > 11) sharedWarnings.push_back("機体の値が範囲外です(" + std::to_string(shot) + ")");
    if (difficulty > 4) sharedWarnings.push_back("難易度の値が範囲外です(" + std::to_string(difficulty) + ")");

    const std::string date = readFixedString(buf, headerSize + 0x04, 6);
    const std::string name = sjisToUtf8(readFixedString(buf, headerSize + 0x0A, 8));
    const bool isPractice = buf[headerSize + 0x13] != 0;
    const int spellcardNumber = static_cast<int16_t>(readU16(buf, headerSize + 0x14));
    const std::string spellcardName = sjisToUtf8(readFixedString(buf, headerSize + 0x16, 48));
    const uint32_t finalScore = readU32(buf, headerSize + 0x48) * 10u;
    const float slowdown = readF32(buf, headerSize + 0xB0);
    if (!std::isfinite(slowdown) || slowdown < 0.0f || slowdown > 100.0f) {
        sharedWarnings.push_back("処理落ち率の値がおかしいです");
    }
    // バージョン文字列("00d" -> "1.00d")
    std::string versionText = readFixedString(buf, headerSize + 0xC6, 6);
    if (!versionText.empty() && versionText[0] >= '0' && versionText[0] <= '9') {
        versionText = "1." + versionText;
    }

    uint32_t stageOffsets[9];
    uint32_t fpsOffsets[9];
    int presentCount = 0;
    int lastPresent = -1;
    for (int i = 0; i < 9; ++i) {
        stageOffsets[i] = readU32(buf, 0x20 + static_cast<size_t>(i) * 4);
        fpsOffsets[i] = readU32(buf, 0x44 + static_cast<size_t>(i) * 4);
        if (stageOffsets[i] != 0) {
            ++presentCount;
            lastPresent = i;
        }
    }
    if (presentCount == 0) return fail("ひゅい!?ステージのデータを読み込めませんでした");

    // 末尾のユーザーデータ("USER" + 大きさ + 4バイト + SJISテキスト)
    std::string userText;
    std::string trailerText;
    if (fileSize < file.size()) {
        userText.assign(file.begin() + fileSize, file.end());
        if (userText.size() > 12 && std::memcmp(userText.data(), "USER", 4) == 0) {
            trailerText = sjisToUtf8(userText.substr(12));
            std::string cleaned;
            for (char c : trailerText) if (c != '\r' && c != '\0') cleaned.push_back(c);
            trailerText = cleaned;
        }
    }

    // th12のユーザーデータと同じ書式のテキストを作っておくと、
    // 既存のメタ情報表示(parseReplayMeta)がそのまま使える
    static const char* charaRaw[] = {"ReimuYukari", "MarisaAlice", "SakuyaRemilia", "YoumuYuyuko",
                                     "Reimu", "Yukari", "Marisa", "Alice",
                                     "Sakuya", "Remilia", "Youmu", "Yuyuko"};
    std::string userInfo = "東方永夜抄 〜 Imperishable Night.\n";
    userInfo += "Version " + (versionText.empty() ? std::string("?") : versionText) + "\n";
    userInfo += "Name " + name + "\n";
    userInfo += "Date " + date + "\n";
    userInfo += std::string("Chara ") + (shot <= 11 ? charaRaw[shot] : "?") + "\n";
    userInfo += "Rank " + difficultyName(difficulty) + "\n";
    if (isPractice || spellcardNumber >= 0) {
        userInfo += "Spell Practice";
        // スペルカード番号は0始まりで記録されている
        if (spellcardNumber >= 0) userInfo += " No." + std::to_string(spellcardNumber + 1);
        if (!spellcardName.empty()) userInfo += " " + spellcardName;
        userInfo += "\n";
    } else {
        userInfo += lastPresent == 8 ? "Extra Stage\n"
                                     : "Stage " + std::string(stageNames[lastPresent]) + "\n";
    }
    userInfo += "Score " + std::to_string(finalScore) + "\n";
    {
        char slowBuf[128];
        std::snprintf(slowBuf, sizeof(slowBuf), "Slow Rate %.3f%%\n", static_cast<double>(slowdown));
        userInfo += slowBuf;
    }
    if (!trailerText.empty()) userInfo += trailerText;

    ReplayHeaderInfo header;
    header.stageCount = presentCount;
    header.charaIndex = shot <= 11 ? shot : -1;
    header.shotType = -1; // 機体はshotだけで決まる
    header.difficulty = difficulty;

    ParseResult r;
    bool hasPrevEndScore = false;
    uint32_t prevEndScore = 0;
    for (int stage = 0; stage < 9; ++stage) {
        const uint32_t offset = stageOffsets[stage];
        if (offset == 0) continue;
        const std::string label = stageNames[stage];
        if (offset < headerSize || static_cast<size_t>(offset) + stageHeaderSize > buf.size()) {
            sharedWarnings.push_back("ステージ" + label + "の位置がデータの範囲外です。読み飛ばします");
            continue;
        }
        // ステージの終わりは次のステージか記録FPS列の開始位置(無ければ末尾)
        size_t stageEnd = buf.size();
        for (int i = 0; i < 9; ++i) {
            if (stageOffsets[i] > offset) stageEnd = std::min<size_t>(stageEnd, stageOffsets[i]);
            if (fpsOffsets[i] > offset) stageEnd = std::min<size_t>(stageEnd, fpsOffsets[i]);
        }

        ReplayData d;
        d.gameId = "th08";
        d.score = finalScore;
        d.stageNumber = stageNumbers[stage];
        d.stageName = label;
        d.header = header;
        d.userText = userText;
        if (userInfo.find("\nPRAC{") == std::string::npos) userInfo += extractThpracLine(file);
        d.userInfo = userInfo;
        d.hasEndScore = true;
        d.endScore = readU32(buf, offset) * 10u;
        // 開始スコアは直前に記録されているステージ終了時のスコア(分岐があるため)
        d.startScore = hasPrevEndScore ? prevEndScore : 0;
        hasPrevEndScore = true;
        prevEndScore = d.endScore;
        d.hasStageStartState = true;
        d.startPointItems = static_cast<int>(readU32(buf, offset + 0x04));
        d.startGraze = static_cast<int>(readU32(buf, offset + 0x08));
        d.startPiv = static_cast<int>(readU32(buf, offset + 0x14));
        d.startYoukaiGauge = static_cast<int16_t>(readU16(buf, offset + 0x18));
        d.startPower = buf[offset + 0x1C];
        d.startLives = buf[offset + 0x1D];
        d.startBombs = buf[offset + 0x1E];
        d.startRank = buf[offset + 0x1F];
        d.startClock = buf[offset + 0x22];

        // 入力レコード列(フレームごとに2バイト)を読む
        const size_t recordStart = static_cast<size_t>(offset) + stageHeaderSize;
        size_t frameCount = stageEnd > recordStart ? (stageEnd - recordStart) / 2 : 0;
        if (frameCount > maxStageFrames) {
            d.warnings.push_back("ステージ" + label + "のフレーム数が大きすぎます。途中で打ち切ります");
            frameCount = maxStageFrames;
        }
        d.frames.resize(frameCount);
        uint16_t prevHeld = 0;
        for (size_t i = 0; i < frameCount; ++i) {
            const uint16_t held = static_cast<uint16_t>(readU16(buf, recordStart + i * 2) & capturedKeyMask);
            FrameInput& f = d.frames[i];
            f.held = held;
            f.pressed = static_cast<uint16_t>(held & ~prevHeld);
            f.released = static_cast<uint16_t>(prevHeld & ~held);
            prevHeld = held;
        }

        // 記録FPS列(30フレームごとに1バイト)
        const uint32_t fpsOffset = fpsOffsets[stage];
        if (fpsOffset != 0 && fpsOffset < buf.size()) {
            size_t fpsEnd = buf.size();
            for (int i = 0; i < 9; ++i) {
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
