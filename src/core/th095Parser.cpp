#include "core/th095Parser.h"
#include <algorithm>
#include <cstring>
#include "core/decode.h"
#include "core/replayMeta.h"
#include "core/sjis.h"

// 東方文花帖(t95r)の形式。実リプレイ2件(Level 7-6 / Level 2-2)で確認した。
// 暗号化はth10と同じパラメータのブロックXOR2段 + LZSSだった。
//
// ファイル:
//   0x00 char magic[4] = "t95r"
//   0x0C u32 userOffset (ユーザーデータの位置)
//   0x1C u32 compSize (暗号化データの大きさ)
//   0x20 u32 decompSize (展開後の大きさ)
//   0x24 暗号化データ(compSizeバイト)
//   userOffset以降: ユーザーデータ("USER"チャンク列。情報とコメント)
// 復号: decryptData(0x400, 0xAA, 0xE1, reset) -> decryptData(0x80, 0x3D, 0x7A)
//       -> unlzss
//
// 展開後のヘッダ:
//   0x00 u16 sceneIndex (通し番号と推定)
//   0x02 u8 level-1
//   0x03 u8 scene-1
//   0x07 char name[9]
//   0x10 u32 timestamp
//   0x14 u32 score
//   以降は設定・キーコンフィグなど(未解析)
//   0xF0 u32 inputSize (入力レコード列のバイト数)
//   0xF4 u32 fpsCount (記録FPS列のバイト数)
//   0xF8 入力レコード列。各6バイト: held u16, pressed u16, released u16。
//        その後に記録FPS列(30フレームごとに1バイト)が続く
// キービット: Shot 0x1 / Bomb 0x2 / Focus 0x4 / Up 0x10 / Down 0x20 /
//             Left 0x40 / Right 0x80 (th06と同じ並びと推定)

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
    constexpr size_t inputOffset = 0xF8;
} // namespace

ParseResult parseTh095(const std::vector<uint8_t>& file) {
    if (file.size() < fileHeaderSize) return fail("ファイルが小さすぎます");
    if (std::memcmp(file.data(), "t95r", 4) != 0) return fail("th095のリプレイではありません(t95rが見つかりません)");

    const uint32_t userOffset = readU32(file, 0x0C);
    const uint32_t compSize = readU32(file, 0x1C);
    const uint32_t decompSize = readU32(file, 0x20);
    if (compSize > file.size() - fileHeaderSize) {
        return fail("圧縮データの範囲がファイルを超えています");
    }
    if (decompSize > 64u * 1024 * 1024) return fail("展開後の大きさが大きすぎます");

    const std::vector<uint8_t> enc(file.begin() + fileHeaderSize,
                                   file.begin() + fileHeaderSize + compSize);
    const std::vector<uint8_t> stage1 = decryptData(enc, 0x400, 0xAA, 0xE1, true);
    const std::vector<uint8_t> stage2 = decryptData(stage1, 0x80, 0x3D, 0x7A, false);
    const std::vector<uint8_t> data = unlzss(stage2, decompSize);
    if (data.size() < inputOffset) return fail("展開後のデータが小さすぎます");

    std::vector<std::string> warnings;
    if (data.size() != decompSize) {
        warnings.push_back("展開後サイズがヘッダの申告値と一致しません(" +
            std::to_string(data.size()) + " / " + std::to_string(decompSize) + ")");
    }

    const int level = data[2] + 1;
    const int scene = data[3] + 1;
    const uint32_t score = readU32(data, 0x14);
    const uint32_t inputSize = readU32(data, 0xF0);
    const uint32_t fpsCount = readU32(data, 0xF4);
    if (inputSize > data.size() - inputOffset) {
        return fail("入力データの範囲が展開後のデータを超えています");
    }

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
    d.gameId = "th095";
    d.score = score;
    d.stageNumber = level;
    d.stageName = std::to_string(level) + "-" + std::to_string(scene);
    d.header.timestamp = readU32(data, 0x10);
    d.header.stageCount = 1;
    d.header.charaIndex = 0; // 文のみ
    d.header.shotType = -1;
    d.header.difficulty = -1; // 難易度の概念がない
    d.userText = userText;
    d.userInfo = userInfo;
    d.warnings = warnings;

    const size_t frameCount = inputSize / 6;
    d.frames.resize(frameCount);
    for (size_t i = 0; i < frameCount; ++i) {
        const size_t off = inputOffset + i * 6;
        FrameInput& f = d.frames[i];
        f.held = readU16(data, off);
        f.pressed = readU16(data, off + 2);
        f.released = readU16(data, off + 4);
    }
    const size_t fpsStart = inputOffset + static_cast<size_t>(inputSize);
    const size_t fpsAvailable = data.size() > fpsStart ? data.size() - fpsStart : 0;
    const size_t fpsTake = std::min<size_t>(fpsCount, fpsAvailable);
    d.fpsSamples.assign(data.begin() + static_cast<std::ptrdiff_t>(fpsStart),
                        data.begin() + static_cast<std::ptrdiff_t>(fpsStart + fpsTake));

    ParseResult r;
    r.ok = true;
    r.stages.push_back(std::move(d));
    return r;
}
