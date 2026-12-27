#include "core/th09Parser.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>
#include "core/decode.h"
#include "core/replayMeta.h"
#include "core/sjis.h"

// 東方花映塚(T9RP)の形式。
// 難読化・チェックサム・LZSSはth08と同じ手順。ヘッダとステージの並びは
// thrpy-parser の parse09 / Th09 の構造定義と、実リプレイ3件
// (Story Easy / Extra / Match 人vs式)で確認した。
//
// ファイル:
//   0x00 char magic[4] = "T9RP"
//   0x04 u16 version (=2)
//   0x0C u32 fileSize (ユーザーデータを除いた大きさ)
//   0x10 u32 checksum = 0x3f000318 + 復号後の0x15以降(fileSizeまで)の和
//   0x15 u8 key (難読化の鍵。ここ自体は平文)
//   0x18 u32 compSize (LZSS圧縮データの大きさ。ここから難読化されている)
//   0x1C u32 decompSize (LZSS展開後の大きさ)
//   0x20 u32 stageOffsets[20] (展開後のデータ内での位置。無いものは0)
//        0〜8: 1Pのステージ1〜9、9: 1Pの対戦(Match)、
//        10〜18: 2Pのステージ1〜9、19: 2Pの対戦
//   0x70 u32 unknownOffsets[20]
//        0〜9は1Pステージデータの複製(スコア・機体・残機が0)を指し、
//        10〜19は記録FPS列(30フレームごとに1バイト)を指す
//   0xC0 LZSS圧縮データ。展開すると下のヘッダ以降が続く
//   fileSize以降: ユーザーデータ("USER" + 大きさ + 4バイト + SJISテキスト)
// 難読化: 0x18以降のi番目のバイトに key + 7*i を足してあるので、引いて戻す。
//
// 展開後のヘッダ(0xC0から):
//   0x00 u32 unknown
//   0x04 char date[10] ("YY/MM/DD")
//   0x0E char name[9]
//   0x17 u8 difficulty (0:Easy 1:Normal 2:Hard 3:Lunatic 4:Extra)
//   以降は設定など(未解析。ステージは0x1ECから始まるのが普通)
//
// ステージ(ヘッダ18バイト。最後の方は実サンプルからの推定):
//   0x00 u32 score (ステージ開始時のスコアの1/10。最終スコアは記録されていない)
//   0x04 u16 seed (1Pと2Pで同じ)
//   0x06 u8 shot (機体。0:霊夢 1:魔理沙 2:咲夜 3:妖夢 4:鈴仙 5:チルノ
//        6:リリカ 7:メルラン 8:ルナサ 9:ミスティア 10:てゐ 11:文
//        12:小町 13:映姫)
//   0x07 u8 ai (0:人間 1:AI)
//   0x08 u8 lives (開始時の残機)
//   0x09 unknown[9]
//   0x12 入力レコード列。各2バイト: u16 inputKey。フレームごとに1レコード。
//        AI側の入力は記録されておらず全て0(人間同士の対戦では記録されるはず)
// キービット: Shot 0x1 / Bomb 0x2 / Focus 0x4 / Up 0x10 / Down 0x20 /
//             Left 0x40 / Right 0x80 / Skip 0x100 (th06と同じ並びと推定)

namespace {
    uint32_t readU32(const std::vector<uint8_t>& b, size_t off) {
        return static_cast<uint32_t>(b[off]) | (static_cast<uint32_t>(b[off + 1]) << 8) |
            (static_cast<uint32_t>(b[off + 2]) << 16) | (static_cast<uint32_t>(b[off + 3]) << 24);
    }

    uint16_t readU16(const std::vector<uint8_t>& b, size_t off) {
        return static_cast<uint16_t>(b[off] | (b[off + 1] << 8));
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

    constexpr size_t headerSize = 0xC0;
    constexpr size_t stageHeaderSize = 18;
    constexpr uint16_t capturedKeyMask = 0x1F7; // Shot|Bomb|Focus|方向|Skip
    constexpr size_t maxStageFrames = 2000000; // 壊れたファイルで巨大確保しないための上限
    constexpr const char* charaRaw[] = {"Reimu", "Marisa", "Sakuya", "Youmu", "Reisen", "Cirno",
                                        "Lyrica", "Merlin", "Lunasa", "Mystia", "Tewi", "Aya",
                                        "Komachi", "Shikieiki"};
    constexpr const char* charaJa[] = {"霊夢", "魔理沙", "咲夜", "妖夢", "鈴仙", "チルノ",
                                       "リリカ", "メルラン", "ルナサ", "ミスティア", "てゐ", "文",
                                       "小町", "映姫"};
} // namespace

ParseResult parseTh09(const std::vector<uint8_t>& file) {
    if (file.size() < headerSize) return fail("ファイルが小さすぎます");
    if (std::memcmp(file.data(), "T9RP", 4) != 0) return fail("th09のリプレイではありません(T9RPが見つかりません)");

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
    if (decomp.size() < 0x18) return fail("展開後のデータが小さすぎます");

    // 展開後の全体像: ヘッダ(0xC0) + 展開データ。オフセット類はこの座標系
    std::vector<uint8_t> buf(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(headerSize));
    buf.insert(buf.end(), decomp.begin(), decomp.end());

    const std::string date = readFixedString(buf, headerSize + 0x04, 10);
    const std::string name = sjisToUtf8(readFixedString(buf, headerSize + 0x0E, 9));
    const int difficulty = buf[headerSize + 0x17];
    if (difficulty > 4) sharedWarnings.push_back("難易度の値が範囲外です(" + std::to_string(difficulty) + ")");

    uint32_t stageOffsets[20];
    uint32_t unknownOffsets[20];
    for (int i = 0; i < 20; ++i) {
        stageOffsets[i] = readU32(buf, 0x20 + static_cast<size_t>(i) * 4);
        unknownOffsets[i] = readU32(buf, 0x70 + static_cast<size_t>(i) * 4);
    }
    const bool isMatch = stageOffsets[9] != 0;
    int presentCount = 0;
    int lastPresent = -1;
    for (int i = 0; i < 10; ++i) {
        if (stageOffsets[i] != 0) {
            ++presentCount;
            lastPresent = i;
        }
    }
    if (presentCount == 0) return fail("ひゅい!?ステージのデータを読み込めませんでした");

    // 1Pの機体と、最終スコアの代わりになる最終ステージ開始時のスコア
    const size_t lastOffset = stageOffsets[lastPresent];
    const int shot = lastOffset + 6 < buf.size() ? buf[lastOffset + 6] : -1;
    if (shot > 13) sharedWarnings.push_back("機体の値が範囲外です(" + std::to_string(shot) + ")");
    const uint32_t lastStartScore = lastOffset + 4 <= buf.size() ? readU32(buf, lastOffset) * 10u : 0;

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
    // バージョンはユーザーデータの「ver 1.50a」から拾う
    std::string versionText;
    const size_t verPos = trailerText.find("ver ");
    if (verPos != std::string::npos) {
        const size_t end = trailerText.find_first_of(" \n", verPos + 4);
        versionText = trailerText.substr(verPos + 4, end - (verPos + 4));
    }

    // th12のユーザーデータと同じ書式のテキストを作っておくと、
    // 既存のメタ情報表示(parseReplayMeta)がそのまま使える。
    // 最終スコアは記録されていないので、最終ステージ開始時のスコアを入れる
    std::string userInfo = "東方花映塚 〜 Phantasmagoria of Flower View.\n";
    userInfo += "Version " + (versionText.empty() ? std::string("?") : versionText) + "\n";
    userInfo += "Name " + name + "\n";
    userInfo += "Date " + date + "\n";
    userInfo += std::string("Chara ") + (shot >= 0 && shot <= 13 ? charaRaw[shot] : "?") + "\n";
    userInfo += "Rank " + difficultyName(difficulty) + "\n";
    userInfo += isMatch ? "Match\n"
                        : (difficulty == 4 ? "Extra Stage " : "Stage ") +
                              std::to_string(lastPresent + 1) + "\n";
    userInfo += "Score " + std::to_string(lastStartScore) + "\n";
    userInfo += "Slow Rate -\n";
    if (!trailerText.empty()) userInfo += trailerText;

    ReplayHeaderInfo header;
    header.stageCount = presentCount;
    header.charaIndex = shot >= 0 && shot <= 13 ? shot : -1;
    header.shotType = -1; // 機体はshotだけで決まる
    header.difficulty = difficulty;

    ParseResult r;
    // 1P側(0〜9)と、入力が記録されている場合だけ2P側(10〜19)も読む
    for (int side = 0; side < 2; ++side) {
        for (int stage = 0; stage < 10; ++stage) {
            const int slot = side * 10 + stage;
            const uint32_t offset = stageOffsets[slot];
            if (offset == 0) continue;
            const std::string label = isMatch ? "Match" : std::to_string(stage + 1);
            if (offset < headerSize || static_cast<size_t>(offset) + stageHeaderSize > buf.size()) {
                sharedWarnings.push_back("ステージ" + label + "の位置がデータの範囲外です。読み飛ばします");
                continue;
            }
            // ステージの終わりは次のブロックの開始位置(無ければ末尾)
            size_t stageEnd = buf.size();
            for (int i = 0; i < 20; ++i) {
                if (stageOffsets[i] > offset) stageEnd = std::min<size_t>(stageEnd, stageOffsets[i]);
                if (unknownOffsets[i] > offset) stageEnd = std::min<size_t>(stageEnd, unknownOffsets[i]);
            }
            const size_t recordStart = static_cast<size_t>(offset) + stageHeaderSize;
            size_t frameCount = stageEnd > recordStart ? (stageEnd - recordStart) / 2 : 0;
            if (side == 1) {
                // AI側は入力が全て0なので、その場合はステージとして出さない
                size_t nonzero = 0;
                for (size_t i = 0; i < frameCount; ++i) {
                    if (readU16(buf, recordStart + i * 2) & capturedKeyMask) ++nonzero;
                }
                if (nonzero == 0) continue;
            }

            ReplayData d;
            d.gameId = "th09";
            d.score = lastStartScore;
            d.stageNumber = isMatch ? 1 : stage + 1;
            d.stageName = side == 0 ? label : label + " (2P)";
            d.header = header;
            d.userText = userText;
            if (userInfo.find("\nPRAC{") == std::string::npos) userInfo += extractThpracLine(file);
        d.userInfo = userInfo;
            d.startScore = readU32(buf, offset) * 10u;
            if (isMatch) {
                // 対戦ではこの値が試合終了時のスコアになる
                d.endScore = d.startScore;
                d.hasEndScore = true;
                d.startScore = 0;
            }
            d.hasStageStartState = true;
            d.startLives = buf[offset + 8];
            // 対戦相手(反対側の同じステージ枠)
            const uint32_t oppOffset = stageOffsets[(1 - side) * 10 + stage];
            if (oppOffset != 0 && static_cast<size_t>(oppOffset) + stageHeaderSize <= buf.size()) {
                const int oppShot = buf[oppOffset + 6];
                if (oppShot <= 13) d.opponentChara = charaJa[oppShot];
                d.opponentScore = readU32(buf, oppOffset) * 10u;
            }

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

            // 記録FPS列は2P側の枠(10〜19)に対応する位置にある
            const uint32_t fpsOffset = unknownOffsets[10 + stage];
            if (fpsOffset != 0 && fpsOffset < buf.size()) {
                size_t fpsEnd = buf.size();
                for (int i = 0; i < 20; ++i) {
                    if (unknownOffsets[i] > fpsOffset) fpsEnd = std::min<size_t>(fpsEnd, unknownOffsets[i]);
                }
                d.fpsSamples.assign(buf.begin() + static_cast<std::ptrdiff_t>(fpsOffset),
                                    buf.begin() + static_cast<std::ptrdiff_t>(fpsEnd));
            }
            r.stages.push_back(std::move(d));
        }
    }
    if (r.stages.empty()) return fail("ひゅい!?ステージのデータを読み込めませんでした");
    for (ReplayData& d : r.stages) d.warnings.insert(d.warnings.end(), sharedWarnings.begin(), sharedWarnings.end());
    r.ok = true;
    return r;
}
