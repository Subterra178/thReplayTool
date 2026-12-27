#include "core/th125Parser.h"
#include <algorithm>
#include <cstring>
#include "core/decode.h"
#include "core/replayMeta.h"
#include "core/sjis.h"

// ダブルスポイラー(t125)の形式。実リプレイ2件(Level 2-5 / Level 5-8)で確認した。
// 暗号化はth12と同じパラメータのブロックXOR2段 + LZSSだった。
//
// ファイル:
//   0x00 char magic[4] = "t125"
//   0x0C u32 userOffset (ユーザーデータの位置)
//   0x1C u32 compSize (暗号化データの大きさ)
//   0x20 u32 decompSize (展開後の大きさ)
//   0x24 暗号化データ(compSizeバイト)
//   userOffset以降: ユーザーデータ("USER"チャンク列。情報とコメント)
// 復号: decryptData(0x800, 0x5E, 0xE1, reset) -> decryptData(0x40, 0x7D, 0x3A)
//       -> unlzss
//
// 展開後のヘッダ:
//   0x00 char name[8]
//   0x0C u32 timestamp
//   0x14 u32 score
//   0x58 u32 chara (0=文、1=はたて)
//   0x60 u32 level-1
//   0x64 u32 scene-1
//   0x6C u32 frameCount
//   0x70 u32 inputSize (入力+記録FPS列のバイト数)
//   以降は設定・キーコンフィグなど(未解析)
//   0x108 入力レコード列。各3バイト: held u8, pressed u8, released u8。
//         その後に記録FPS列(30フレームごとに1バイト)が続く
// キービット: Shot 0x1 / Bomb 0x2 / Focus 0x4 / Up 0x8 / Down 0x10 /
//             Left 0x20 / Right 0x40 / Skip 0x80 (1バイトに詰めた並びと推定。
//             方向は0x8/0x10と0x20/0x40が反対ペアであることを実サンプルで確認)
namespace {
    uint32_t readU32(const std::vector<uint8_t>& b, size_t off) {
        return static_cast<uint32_t>(b[off]) | (static_cast<uint32_t>(b[off + 1]) << 8) |
            (static_cast<uint32_t>(b[off + 2]) << 16) | (static_cast<uint32_t>(b[off + 3]) << 24);
    }


    ParseResult fail(const std::string& message) {
        ParseResult r;
        r.error = message;
        return r;
    }

    constexpr size_t fileHeaderSize = 0x24;
    constexpr size_t inputOffset = 0x108;
} // namespace

ParseResult parseTh125(const std::vector<uint8_t>& file) {
    if (file.size() < fileHeaderSize) return fail("ファイルが小さすぎます");
    if (std::memcmp(file.data(), "t125", 4) != 0) return fail("th125のリプレイではありません(t125が見つかりません)");

    const uint32_t userOffset = readU32(file, 0x0C);
    const uint32_t compSize = readU32(file, 0x1C);
    const uint32_t decompSize = readU32(file, 0x20);
    if (compSize > file.size() - fileHeaderSize) {
        return fail("圧縮データの範囲がファイルを超えています");
    }
    if (decompSize > 64u * 1024 * 1024) return fail("展開後の大きさが大きすぎます");

    const std::vector<uint8_t> enc(file.begin() + fileHeaderSize,
                                   file.begin() + fileHeaderSize + compSize);
    const std::vector<uint8_t> stage1 = decryptData(enc, 0x800, 0x5E, 0xE1, true);
    const std::vector<uint8_t> stage2 = decryptData(stage1, 0x40, 0x7D, 0x3A, false);
    const std::vector<uint8_t> data = unlzss(stage2, decompSize);
    if (data.size() < inputOffset) return fail("展開後のデータが小さすぎます");

    std::vector<std::string> warnings;
    if (data.size() != decompSize) {
        warnings.push_back("展開後サイズがヘッダの申告値と一致しません(" +
            std::to_string(data.size()) + " / " + std::to_string(decompSize) + ")");
    }

    const int level = static_cast<int>(readU32(data, 0x60) + 1u);
    const int scene = static_cast<int>(readU32(data, 0x64) + 1u);
    const uint32_t score = readU32(data, 0x14);
    uint32_t frameCount = readU32(data, 0x6C);
    const uint32_t inputSize = readU32(data, 0x70);
    if (inputSize > data.size() - inputOffset) {
        return fail("入力データの範囲が展開後のデータを超えています");
    }

    // frameCountがinputSizeと合わない壊れたファイルで巨大確保・範囲外読みしないように
    if (static_cast<uint64_t>(frameCount) * 3 > inputSize) {
        warnings.push_back("フレーム数が入力データの大きさと合いません。入力データの範囲に切り詰めます");
        frameCount = inputSize / 3;
    }
    const uint32_t fpsCount = inputSize - frameCount * 3;

    // ユーザーデータ("USER"チャンク列)。情報テキストとコメントが入っている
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

    ReplayData d;
    d.gameId = "th125";
    d.score = score;
    d.stageNumber = level;
    d.stageName = std::to_string(level) + "-" + std::to_string(scene);
    d.header.timestamp = readU32(data, 0x0C);
    d.header.stageCount = 1;
    d.header.charaIndex = static_cast<int>(readU32(data, 0x58)); // 0=文、1=はたて
    d.header.shotType = -1;
    d.header.difficulty = -1; // 難易度の概念がない
    d.userText = userText;
    d.userInfo = userInfo;
    d.warnings = warnings;

    d.frames.resize(frameCount);
    for (size_t i = 0; i < frameCount; ++i) {
        const size_t off = inputOffset + i * 3;
        FrameInput& f = d.frames[i];
        f.held = data[off];
        f.pressed = data[off + 1];
        f.released = data[off + 2];
    }
    const size_t fpsStart = inputOffset + static_cast<size_t>(frameCount) * 3;
    const size_t fpsAvailable = data.size() > fpsStart ? data.size() - fpsStart : 0;
    const size_t fpsTake = std::min<size_t>(fpsCount, fpsAvailable);
    d.fpsSamples.assign(data.begin() + static_cast<std::ptrdiff_t>(fpsStart),
                        data.begin() + static_cast<std::ptrdiff_t>(fpsStart + fpsTake));

    ParseResult r;
    r.ok = true;
    r.stages.push_back(std::move(d));
    return r;
}
