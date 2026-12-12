#pragma once
#include <string>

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

std::string displayChara(const std::string& chara);

std::string headerCharaName(int charaIndex, int shotType);
std::string difficultyName(int difficulty);
