#pragma once
#include <cstdint>
#include <string>
#include <vector>

// 1Fの入力
struct FrameInput {
    uint16_t held = 0;
    uint16_t pressed = 0;
    uint16_t released = 0;
    uint16_t events = 0; // ゲーム内イベント(th07のみ。定義はkeyDefs.hのth07Events)
};

// ヘッダーのあたい
struct ReplayHeaderInfo {
    uint32_t timestamp = 0; // 時刻
    int stageCount = 0; // ステージ数
    int charaIndex = -1; // 機体
    int shotType = -1; // 機体
    int difficulty = -1; // 難易度(0:E, 1:N, 2:H, 3:L, 4:Ex)
    int spellPracticeId = -1; // スペルプラクティスのスペルID(-1:通常。th13以降)
};

// 1ステージのデータ
struct ReplayData {
    std::string gameId;
    uint64_t score = 0; // リプレイ全体の最終スコア(ヘッダ)
    int stageNumber = 0; // 1~6, Exは7
    std::string stageName; // ステージ表示名の上書き(th08の4A/6Bなど。空ならstageNumberから作る)
    uint64_t startScore = 0; // ステージを始めた時点のスコア
    uint64_t endScore = 0; // ステージを終えた時点のスコア(hasEndScoreのときのみ有効)
    bool hasEndScore = false;
    // フレーム数が記録から正確に分かるか。
    // th06は最終ステージ以外、ステージの終了フレームが記録されていないため
    // 最後に入力が変わったフレームまでしか分からない(falseになる)
    bool frameCountExact = true;
    // ステージ開始時の状態(hasStageStartStateのときのみ有効)
    bool hasStageStartState = false;
    int startPower = -1; // パワー(th06/th07は0~128、th12は100~400で1.00~4.00)
    int startLives = -1; // 残機
    int startBombs = -1; // ボム
    int startRank = -1; // 内部ランク(th06/th07のみ)
    int startPointItems = -1; // 得点アイテム数(th06/th07のみ)
    // 以下はth07のみ(-1なら無し)
    int startCherry = -1; // 桜点
    int startCherryMax = -1; // 桜点の上限
    int startGraze = -1; // グレイズ数(th07/th12)
    int startMotivation = -1; // やる気(th128、51200 = 100%と推定)
    int startTrance = -1; // 霊界ゲージ(th13)
    int startPiv = -1; // 得点アイテムの価値(th07/th12。表示値に換算済み)
    // 以下はth12のみ(-1なら無し)
    int startLifePieces = -1; // 残機のかけら(表示値に換算済み)
    int startBombPieces = -1; // ボムのかけら
    int startUfoTokens[3] = {-1, -1, -1}; // UFOトークン枠(表示名はkeyDefs.hのth12UfoTokenName)
    // 以下はth08のみ(-1なら無し。妖怪ゲージは-10000~10000で負が人間側)
    int startYoukaiGauge = -10001;
    int startClock = -1; // 時刻の値
    std::string opponentChara; // 対戦相手の機体名(th09のみ)
    uint64_t opponentScore = 0; // 対戦相手のスコア(th09のみ。対戦では終了時)
    ReplayHeaderInfo header; // リプレイ全体のヘッダの値(全ステージ共通)
    std::vector<FrameInput> frames;
    std::vector<uint8_t> fpsSamples; // 30フレームごとの記録FPS(無い形式では空)
    std::string userText; // 末尾のユーザーデータ(生のバイト列)
    std::string userInfo; // ユーザーデータ等をUTF-8にした文字列(名前・日付・PRAC情報etc)
    std::vector<std::string> warnings; // 整合性チェックの警告
};

// ステージの表示名。7面はExtra、th07で難易度がPhantasmならPhantasm
inline std::string stageLabel(const ReplayData& d) {
    if (!d.stageName.empty()) return d.stageName;
    if (d.stageNumber != 7) return std::to_string(d.stageNumber);
    return d.header.difficulty == 5 ? "Phantasm" : "Extra";
}

// パース結果。失敗時: ok=false
struct ParseResult {
    bool ok = false;
    std::string error;
    std::vector<ReplayData> stages;
};
