#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct ReplayMeta {
    std::string title;
    std::string gameVersion;
    std::string name;
    std::string date;
    std::string chara;
    std::string rank;
    std::string progress;
    std::string score;
    std::string slowRate;
    std::string comment;

    // thpracの情報
    bool hasThprac = false;
    std::string thpracVersion;
    int pracMode = -1;
    int pracStage = -1;
    int pracSection = -1;
    int pracPhase = -1;
    int pracLife = -1;
    int pracBomb = -1;
    int pracPower = -1;
};

ReplayMeta parseReplayMeta(const std::string& userInfo);

// ファイルからthpracのPRAC{...}行を探して返す(無ければ空文字列)。
// th08以降はUSERチャンク、th06/th07はファイル末尾のトレーラ形式。
// コメントの溢れ等でユーザーデータのチャンク列が途切れていても拾えるようにするため
std::string extractThpracLine(const std::vector<uint8_t>& file);

std::string displayChara(const std::string& gameId, const std::string& chara);

std::string headerCharaName(const std::string& gameId, int charaIndex, int shotType);
std::string difficultyName(int difficulty);
std::string difficultyName(const std::string& gameId, int difficulty);
