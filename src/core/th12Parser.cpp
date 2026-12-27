#include "core/th12Parser.h"
#include <cstring>
#include "core/decode.h"
#include "core/replayMeta.h"
#include "core/sjis.h"

namespace {
    uint32_t readU32(const std::vector<uint8_t>& b, size_t off) {
        return static_cast<uint32_t>(b[off]) | (static_cast<uint32_t>(b[off + 1]) << 8) |
            (static_cast<uint32_t>(b[off + 2]) << 16) | (static_cast<uint32_t>(b[off + 3]) << 24);
    }

    uint16_t readU16(const std::vector<uint8_t>& b, size_t off) {
        return static_cast<uint16_t>(b[off] | (b[off + 1] << 8));
    }

    constexpr size_t fileHeaderSize = 0x24; // ファイル先頭, 暗号化されていない部分
    constexpr size_t firstStageOffset = 0x70; // 最初のステージブロックが始まる位置
    constexpr size_t stageHeaderSize = 0xA0; // ステージブロックの先頭のヘッダ

    std::string decodeUserChunks(const std::vector<uint8_t>& file, size_t offset) {
        std::string out;
        size_t pos = offset;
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
                std::string text = sjisToUtf8(raw);
                std::string cleaned;
                for (char c : text) if (c != '\r' && c != '\0') cleaned.push_back(c);
                out += cleaned;
                if (out.empty() || out.back() != '\n') out += '\n';
            }
            pos += size;
        }
        return out;
    }

    ParseResult fail(const std::string& message) {
        ParseResult r;
        r.error = message;
        return r;
    }
} // namespace

ParseResult parseTh12(const std::vector<uint8_t>& file) {
    if (file.size() < fileHeaderSize) return fail("ファイルが小さすぎます");
    if (std::memcmp(file.data(), "t12r", 4) != 0) return fail("th12のリプレイではありません(t12rが見つかりません)");

    const uint32_t userOffset = readU32(file, 0x0C);
    const uint32_t compSize = readU32(file, 0x1C);
    const uint32_t decompSize = readU32(file, 0x20);
    if (compSize > file.size() - fileHeaderSize) return fail("あややややや...圧縮データの範囲がファイルを超えているようです!");
    if (decompSize > 64u * 1024 * 1024) return fail("展開後の大きさが大きすぎます");

    const std::vector<uint8_t> enc(file.begin() + fileHeaderSize,
                                   file.begin() + fileHeaderSize + compSize);
    const std::vector<uint8_t> stage1 = decryptData(enc, 0x800, 0x5e, 0xe1, true);
    const std::vector<uint8_t> stage2 = decryptData(stage1, 0x40, 0x7d, 0x3a, false);
    const std::vector<uint8_t> data = unlzss(stage2, decompSize);

    std::vector<std::string> sharedWarnings;
    if (data.size() != decompSize) {
        sharedWarnings.push_back("展開後サイズがヘッダの申告値と一致しません(" +
            std::to_string(data.size()) + " / " + std::to_string(decompSize) + ")");
    }
    if (data.size() < firstStageOffset + stageHeaderSize) return fail("展開後のデータが小さすぎます");

    ReplayHeaderInfo header;
    header.timestamp = readU32(data, 0x0C);
    header.stageCount = static_cast<int>(readU32(data, 0x58));
    header.charaIndex = static_cast<int>(readU32(data, 0x5C));
    header.shotType = static_cast<int>(readU32(data, 0x60));
    header.difficulty = static_cast<int>(readU32(data, 0x64));
    const uint64_t finalScore = static_cast<uint64_t>(readU32(data, 0x14)) * 10; // 記録値は表示スコアの1/10

    std::string userText;
    std::string userInfo;
    if (userOffset < file.size()) {
        userText.assign(file.begin() + userOffset, file.end());
        userInfo = decodeUserChunks(file, userOffset);
    }

    if (userInfo.find("\nPRAC{") == std::string::npos) userInfo += extractThpracLine(file);

    ParseResult r;
    size_t pos = firstStageOffset;
    while (pos + stageHeaderSize <= data.size()) {
        const uint8_t stageNumber = data[pos];
        const uint32_t frameCount = readU32(data, pos + 4);
        const uint32_t sizeField = readU32(data, pos + 8);
        const size_t fpsCount = (static_cast<size_t>(frameCount) + 29) / 30;
        const uint64_t expected = static_cast<uint64_t>(frameCount) * 6 + fpsCount;
        const size_t inputStart = pos + stageHeaderSize;
        if (sizeField != expected || inputStart + expected > data.size()) {
            sharedWarnings.push_back("ステージ " + std::to_string(r.stages.size() + 1) +
                " の大きさがヘッダの値と合いません。ここから先は読み込みませんTT");
            break;
        }

        ReplayData d;
        d.gameId = "th12";
        d.score = finalScore;
        d.stageNumber = stageNumber;
        d.startScore = static_cast<uint64_t>(readU32(data, pos + 0x0C)) * 10;
        // ステージ開始時の状態。オフセットはthrpy-parserのTh12構造定義に基づく
        d.hasStageStartState = true;
        d.startPower = static_cast<int>(readU32(data, pos + 0x10)); // 100~400
        // 得点価値は内部値を表示値に換算する
        d.startPiv = static_cast<int>(readU32(data, pos + 0x14) / 1000) * 10;
        d.startLives = readU16(data, pos + 0x18);
        // 残機のかけらは記録値が表示より1大きい(thrpy-parserの注記)
        const int lifePieces = readU16(data, pos + 0x1A);
        d.startLifePieces = lifePieces > 0 ? lifePieces - 1 : 0;
        d.startBombs = readU16(data, pos + 0x1C);
        d.startBombPieces = readU16(data, pos + 0x1E);
        for (int i = 0; i < 3; ++i)
            d.startUfoTokens[i] = static_cast<int>(readU32(data, pos + 0x20 + i * 4));
        d.startGraze = static_cast<int>(readU32(data, pos + 0x44));
        d.header = header;
        d.userText = userText;
        d.userInfo = userInfo;
        d.frames.resize(frameCount);
        uint16_t prevHeld = 0;
        size_t inconsistent = 0;
        for (uint32_t i = 0; i < frameCount; ++i) {
            const size_t off = inputStart + static_cast<size_t>(i) * 6;
            FrameInput& f = d.frames[i];
            f.held = readU16(data, off);
            f.pressed = readU16(data, off + 2);
            f.released = readU16(data, off + 4);
            const uint16_t expectedHeld = static_cast<uint16_t>((prevHeld | f.pressed) & ~f.released);
            if (expectedHeld != f.held) ++inconsistent;
            prevHeld = f.held;
        }
        if (inconsistent > 0) {
            d.warnings.push_back("成り立たないフレームが " +
                std::to_string(inconsistent) + " 個あります");
        }
        const size_t fpsStart = inputStart + static_cast<size_t>(frameCount) * 6;
        d.fpsSamples.assign(data.begin() + static_cast<std::ptrdiff_t>(fpsStart),
                            data.begin() + static_cast<std::ptrdiff_t>(fpsStart + fpsCount));
        r.stages.push_back(std::move(d));
        pos = inputStart + static_cast<size_t>(expected);
    }
    if (r.stages.empty()) return fail("ひゅい!?ステージのデータを読み込めませんでした");
    if (pos != data.size()) {
        sharedWarnings.push_back("ステージの並びが展開後データの終わりと一致しません(未解析 " +
            std::to_string(data.size() - pos) + " バイト)");
    }
    if (header.stageCount != static_cast<int>(r.stages.size())) {
        sharedWarnings.push_back("ヘッダのステージ数(" + std::to_string(header.stageCount) +
            ")と読めたステージ数(" + std::to_string(r.stages.size()) + ")が違います");
    }
    for (ReplayData& d : r.stages) d.warnings.insert(d.warnings.end(), sharedWarnings.begin(), sharedWarnings.end());
    r.ok = true;
    return r;
}
