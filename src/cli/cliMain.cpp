#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include "analysis/analysis.h"
#include "core/csvExport.h"
#include "core/pathUtil.h"
#include "core/replayMeta.h"
#include "core/th12Parser.h"
#include "core/xlsxExport.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
    std::vector<uint8_t> readFile(const std::string& path, bool& ok) {
        std::ifstream in(pathFromUtf8(path), std::ios::binary);
        ok = static_cast<bool>(in);
        if (!ok) return {};
        return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    }
}

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    if (argc < 2) {
        std::printf("使い方: thReplayTool <replay.rpy> [--stage N] [--csv out.csv] [--xlsx out.xlsx]\n");
        std::printf("  --stage N : 書き出すステージ\n");
        return 1;
    }
    const std::string path = argv[1];
    std::string csvPath;
    std::string xlsxPath;
    size_t stageIndex = 0;
    for (int i = 2; i + 1 < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--csv") csvPath = argv[i + 1];
        if (a == "--xlsx") xlsxPath = argv[i + 1];
        if (a == "--stage") stageIndex = static_cast<size_t>(std::max(1, std::atoi(argv[i + 1]))) - 1;
    }

    bool ok = false;
    const std::vector<uint8_t> file = readFile(path, ok);
    if (!ok) {
        std::printf("ファイルを開けません: %s\n", path.c_str());
        return 1;
    }
    const ParseResult r = parseTh12(file);
    if (!r.ok) {
        std::printf("読み込み失敗: %s\n", r.error.c_str());
        return 1;
    }
    const ReplayData& first = r.stages.front();
    const ReplayHeaderInfo& h = first.header;

    std::printf("ゲーム: %s\n", first.gameId.c_str());
    std::printf("ヘッダ: %s / %s / %d ステージ / 最終スコア %u\n",
                headerCharaName(h.charaIndex, h.shotType).c_str(), difficultyName(h.difficulty).c_str(), h.stageCount,
                first.score);
    for (const ReplayData& d : r.stages) {
        std::string fps = "-";
        if (!d.fpsSamples.empty()) {
            const auto mm = std::minmax_element(d.fpsSamples.begin(), d.fpsSamples.end());
            fps = std::to_string(*mm.first) + "〜" + std::to_string(*mm.second);
        }
        std::printf("  ステージ%d: %zu フレーム(%.1f秒 @60fps) 開始スコア %u 記録FPS %s プレイ終了の目安 %u\n",
                    d.stageNumber, d.frames.size(), d.frames.size() / 60.0, d.startScore, fps.c_str(),
                    findGameplayEnd(d.frames));
    }
    for (const std::string& w : first.warnings) std::printf("警告: %s\n", w.c_str());
    std::printf("--- ユーザーデータ ---\n%s", first.userInfo.c_str());

    if (stageIndex >= r.stages.size()) {
        std::printf("ステージ %zu はありません(全 %zu ステージ)\n", stageIndex + 1, r.stages.size());
        return 1;
    }
    const ReplayData& target = r.stages[stageIndex];
    if (!csvPath.empty()) {
        if (writeFramesCsv(target, csvPath)) std::printf("CSVを書き出しました(ステージ%d): %s\n", target.stageNumber,
                                                         csvPath.c_str());
        else std::printf("あらら...CSVを書き出せませんでした: %s\n", csvPath.c_str());
    }
    if (!xlsxPath.empty()) {
        if (writeFramesXlsx(target, path, xlsxPath)) std::printf("xlsxを書き出しました(ステージ%d): %s\n", target.stageNumber,
                                                                 xlsxPath.c_str());
        else std::printf("えぇぇ...xlsxを書き出せませんでした: %s\n", xlsxPath.c_str());
    }
    return 0;
}
