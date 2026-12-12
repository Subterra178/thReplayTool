#pragma once
#include <cstdint>
#include <string>
#include <vector>

// 1Fの入力
struct FrameInput {
    uint16_t held = 0;
    uint16_t pressed = 0;
    uint16_t released = 0;
};

// ヘッダーのあたい
struct ReplayHeaderInfo {
    uint32_t timestamp = 0; // 時刻
    int stageCount = 0; // ステージ数
    int charaIndex = -1; // 機体
    int shotType = -1; // 機体
    int difficulty = -1; // 難易度(0:E, 1:N, 2:H, 3:L, 4:Ex)
};

// 1ステージのデータ
struct ReplayData {
    std::string gameId;
    uint32_t score = 0; // リプレイ全体の最終スコア(ヘッダ)
    int stageNumber = 0; // 1~6, Exは7
    uint32_t startScore = 0; // ステージを始めた時点のスコア
    ReplayHeaderInfo header; // リプレイ全体のヘッダの値(全ステージ共通)
    std::vector<FrameInput> frames;
    std::vector<uint8_t> fpsSamples; // 30フレームごとの記録FPS
    std::string userText; // 末尾のユーザーデータ(生のバイト列)
    std::string userInfo; // 末尾のユーザーデータをUTF-8に変換した文字列(名前・日付・PRAC情報etc)
    std::vector<std::string> warnings; // 整合性チェックの警告
};
