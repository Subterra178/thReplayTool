#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include "analysis/analysis.h"
#include "core/csvExport.h"
#include "core/keyDefs.h"
#include "core/pathUtil.h"
#include "core/replayMeta.h"
#include "core/replayParser.h"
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

    void printUsage() {
        std::printf("使い方: thReplayTool <replay.rpy> [--stage N] [--csv out.csv] [--xlsx out.xlsx]\n");
        std::printf("  対応: 東方紅魔郷(th06) / 東方紅魔郷 New Classic(th06nc) / 東方妖々夢(th07) / 東方永夜抄(th08) / 東方花映塚(th09) /\n");
        std::printf("        東方文花帖(th095) / 東方風神録(th10) / 東方地霊殿(th11) / 東方星蓮船(th12) /\n");
        std::printf("        ダブルスポイラー(th125) / 妖精大戦争(th128) / 東方神霊廟(th13) /\n");
        std::printf("        東方輝針城(th14) / 弾幕アマノジャク(th143) / 東方紺珠伝(th15) /\n");
        std::printf("        東方天空璋(th16) / 秘封ナイトメアダイアリー(th165) /\n");
        std::printf("        東方鬼形獣(th17) / 東方虹龍洞(th18) /\n");
        std::printf("        東方錦上京(th20) のリプレイ\n");
        std::printf("          (バレットフィリア(th185)と獣王園(th19)はリプレイ機能自体がありません)\n");
        std::printf("  --stage N   : 書き出すステージ(記録されている順に1から)\n");
        std::printf("  --csv FILE  : そのステージのフレーム列をCSVに書き出す\n");
        std::printf("  --xlsx FILE : そのステージのフレーム列をExcel(xlsx)に書き出す\n");
        std::printf("  --help, -h  : この使い方を表示する\n");
    }
}

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    if (argc < 2) {
        printUsage();
        return 1;
    }
    if (std::string(argv[1]) == "--help" || std::string(argv[1]) == "-h") {
        printUsage();
        return 0;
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
    const ParseResult r = parseReplay(file);
    if (!r.ok) {
        std::printf("読み込み失敗: %s\n", r.error.c_str());
        return 1;
    }
    const ReplayData& first = r.stages.front();
    const ReplayHeaderInfo& h = first.header;

    std::printf("ゲーム: %s\n", first.gameId.c_str());
    std::printf("ヘッダ: %s / %s / %d ステージ / 最終スコア %llu\n",
                headerCharaName(first.gameId, h.charaIndex, h.shotType).c_str(), difficultyName(first.gameId, h.difficulty).c_str(), h.stageCount,
                (unsigned long long)first.score);
    if (h.spellPracticeId >= 0) {
        std::printf("種別: スペルプラクティス(スペルID %d)\n", h.spellPracticeId);
    }
    {
        const ReplayMeta meta = parseReplayMeta(first.userInfo);
        if (meta.hasThprac && meta.pracMode == 0) {
            std::printf("ThPrac: v%s(通常プレイ。ズレ修正用データ付き)\n", meta.thpracVersion.c_str());
        } else if (meta.hasThprac) {
            std::printf("ThPrac: v%s(stage %d / section %d / phase %d / 残機%d ボム%d パワー%d)\n",
                        meta.thpracVersion.c_str(), meta.pracStage, meta.pracSection, meta.pracPhase,
                        meta.pracLife, meta.pracBomb, meta.pracPower);
        }
    }
    for (const ReplayData& d : r.stages) {
        std::string fps = "-";
        if (!d.fpsSamples.empty()) {
            const auto mm = std::minmax_element(d.fpsSamples.begin(), d.fpsSamples.end());
            fps = std::to_string(*mm.first) + "〜" + std::to_string(*mm.second);
        }
        std::printf("  ステージ%s: %zu%s フレーム(%.1f秒 @60fps) 開始スコア %llu 記録FPS %s プレイ終了の目安 %u\n",
                    stageLabel(d).c_str(), d.frames.size(), d.frameCountExact ? "" : "以上",
                    d.frames.size() / 60.0, (unsigned long long)d.startScore, fps.c_str(), findGameplayEnd(d.frames));
        if (d.hasEndScore || d.hasStageStartState) {
            std::printf("    ");
            if (d.hasEndScore) std::printf("終了時スコア %llu ", (unsigned long long)d.endScore);
            if (d.hasStageStartState) {
                if (d.gameId == "th09") {
                    std::printf("開始時: 残機%d 対戦相手 %s(スコア %llu)",
                                d.startLives, d.opponentChara.c_str(), (unsigned long long)d.opponentScore);
                } else if (d.gameId == "th10") {
                    std::printf("開始時: 残機%d パワー%.2f 得点価値%d",
                                d.startLives, d.startPower / 20.0, d.startPiv);
                } else if (d.gameId == "th11") {
                    std::printf("開始時: 残機%d(かけら%d) パワー%.2f グレイズ%d 得点価値%d",
                                d.startLives, d.startLifePieces, d.startPower / 20.0,
                                d.startGraze, d.startPiv);
                } else if (d.gameId == "th13") {
                    std::printf("開始時: 残機%d(かけら%d) ボム%d(かけら%d) パワー%.2f 得点価値%d 霊界%d",
                                d.startLives, d.startLifePieces, d.startBombs, d.startBombPieces,
                                d.startPower / 100.0, d.startPiv, d.startTrance);
                } else if (d.gameId == "th14" || d.gameId == "th15" || d.gameId == "th16" || d.gameId == "th17" || d.gameId == "th18" || d.gameId == "th20") {
                    std::printf("開始時: 残機%d(かけら%d) ボム%d(かけら%d) パワー%.2f グレイズ%d 得点価値%d",
                                d.startLives, d.startLifePieces, d.startBombs, d.startBombPieces,
                                d.startPower / 100.0, d.startGraze, d.startPiv);
                } else if (d.gameId == "th128") {
                    std::printf("開始時: やる気%.1f%% グレイズ%d",
                                d.startMotivation / 512.0, d.startGraze);
                } else if (d.gameId == "th12") {
                    std::printf("開始時: 残機%d(かけら%d) ボム%d(かけら%d) パワー%.2f グレイズ%d 得点価値%d UFOトークン %s/%s/%s",
                                d.startLives, d.startLifePieces, d.startBombs, d.startBombPieces,
                                d.startPower / 100.0, d.startGraze, d.startPiv,
                                th12UfoTokenName(d.startUfoTokens[0]),
                                th12UfoTokenName(d.startUfoTokens[1]),
                                th12UfoTokenName(d.startUfoTokens[2]));
                } else {
                    std::printf("開始時: 残機%d ボム%d パワー%d ランク%d 得点アイテム%d",
                                d.startLives, d.startBombs, d.startPower, d.startRank, d.startPointItems);
                    if (d.startCherry >= 0) {
                        std::printf(" 桜点%d/%d グレイズ%d 得点価値%d",
                                    d.startCherry, d.startCherryMax, d.startGraze, d.startPiv);
                    } else if (d.startYoukaiGauge > -10001) {
                        std::printf(" グレイズ%d 得点価値%d 妖怪ゲージ%.2f 時刻%d",
                                    d.startGraze, d.startPiv, d.startYoukaiGauge / 100.0, d.startClock);
                    }
                }
            }
            std::printf("\n");
        }
        if (!eventsForGame(d.gameId).empty()) {
            std::printf("    イベント発生フレーム数:");
            for (const EventDef& e : eventsForGame(d.gameId)) {
                size_t count = 0;
                for (const FrameInput& f : d.frames) if (f.events & e.mask) ++count;
                std::printf(" %s%zu", e.nameJa, count);
            }
            std::printf("\n");
        }
    }
    // 警告は全ステージ分を重複なしで
    std::vector<std::string> shownWarnings;
    for (const ReplayData& d : r.stages) {
        for (const std::string& w : d.warnings) {
            if (std::find(shownWarnings.begin(), shownWarnings.end(), w) == shownWarnings.end()) {
                shownWarnings.push_back(w);
                std::printf("警告: %s\n", w.c_str());
            }
        }
    }
    std::printf("--- ユーザーデータ ---\n%s", first.userInfo.c_str());
    if (!first.userInfo.empty() && first.userInfo.back() != '\n') std::printf("\n");

    if (stageIndex >= r.stages.size()) {
        std::printf("ステージ %zu はありません(全 %zu ステージ)\n", stageIndex + 1, r.stages.size());
        return 1;
    }
    const ReplayData& target = r.stages[stageIndex];
    if (!csvPath.empty()) {
        if (writeFramesCsv(target, csvPath)) std::printf("CSVを書き出しました(ステージ%s): %s\n",
                                                         stageLabel(target).c_str(), csvPath.c_str());
        else std::printf("あらら...CSVを書き出せませんでした: %s\n", csvPath.c_str());
    }
    if (!xlsxPath.empty()) {
        if (writeFramesXlsx(target, path, xlsxPath)) std::printf("xlsxを書き出しました(ステージ%s): %s\n",
                                                                 stageLabel(target).c_str(),
                                                                 xlsxPath.c_str());
        else std::printf("えぇぇ...xlsxを書き出せませんでした: %s\n", xlsxPath.c_str());
    }
    return 0;
}
