#include "core/replayMeta.h"
#include <cstdlib>
#include <sstream>
#include <vector>

namespace {
    std::string trim(const std::string& s) {
        size_t b = 0;
        size_t e = s.size();
        while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r')) ++b;
        while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r')) --e;
        return s.substr(b, e - b);
    }

    bool startsWith(const std::string& s, const char* prefix) {
        return s.rfind(prefix, 0) == 0;
    }

    int jsonInt(const std::string& json, const std::string& key) {
        const std::string needle = "\"" + key + "\":";
        const size_t pos = json.find(needle);
        if (pos == std::string::npos) return -1;
        return std::atoi(json.c_str() + pos + needle.size());
    }

    std::string jsonString(const std::string& json, const std::string& key) {
        const std::string needle = "\"" + key + "\":\"";
        const size_t pos = json.find(needle);
        if (pos == std::string::npos) return "";
        const size_t start = pos + needle.size();
        const size_t end = json.find('"', start);
        return end == std::string::npos ? "" : json.substr(start, end - start);
    }
}

ReplayMeta parseReplayMeta(const std::string& userInfo) {
    ReplayMeta m;
    std::vector<std::string> lines;
    std::istringstream in(userInfo);
    std::string line;
    while (std::getline(in, line)) lines.push_back(trim(line));

    bool afterRank = false;
    bool afterSlow = false;
    for (size_t i = 0; i < lines.size(); ++i) {
        const std::string& l = lines[i];
        if (l.empty()) continue;
        if (i == 0 && !startsWith(l, "Version ")) m.title = l;
        else if (startsWith(l, "Version ")) m.gameVersion = trim(l.substr(8));
        else if (startsWith(l, "Name ")) m.name = trim(l.substr(5));
        else if (startsWith(l, "Date ")) m.date = trim(l.substr(5));
        else if (startsWith(l, "Chara ")) m.chara = trim(l.substr(6));
        else if (startsWith(l, "Rank ")) {
            m.rank = trim(l.substr(5));
            afterRank = true;
            continue;
        }
        else if (startsWith(l, "Score ")) m.score = trim(l.substr(6));
        else if (startsWith(l, "Slow Rate ")) {
            m.slowRate = trim(l.substr(10));
            afterSlow = true;
            continue;
        }
        else if (startsWith(l, "PRAC{")) {
            const std::string json = l.substr(4);
            m.hasThprac = true;
            m.thpracVersion = jsonString(json, "version");
            m.pracMode = jsonInt(json, "mode");
            m.pracStage = jsonInt(json, "stage");
            m.pracSection = jsonInt(json, "section");
            m.pracPhase = jsonInt(json, "phase");
            m.pracLife = jsonInt(json, "life");
            m.pracBomb = jsonInt(json, "bomb");
            m.pracPower = jsonInt(json, "power");
        }
        else if (afterRank && m.progress.empty()) m.progress = l;
        else if (afterSlow && m.comment.empty()) m.comment = l;
        afterRank = false;
        afterSlow = false;
    }
    return m;
}

std::string displayChara(const std::string& chara) {
    static const struct {
        const char* raw;
        const char* jp;
    } table[] = {
        {"ReimuA", "霊夢A"}, {"ReimuB", "霊夢B"}, {"MarisaA", "魔理沙A"},
        {"MarisaB", "魔理沙B"}, {"SanaeA", "早苗A"}, {"SanaeB", "早苗B"},
    };
    for (const auto& t : table) if (chara == t.raw) return t.jp;
    return chara;
}

std::string headerCharaName(int charaIndex, int shotType) {
    static const char* names[] = {"霊夢", "魔理沙", "早苗"};
    if (charaIndex < 0 || charaIndex > 2) return "?";
    std::string s = names[charaIndex];
    if (shotType == 0) s += "A";
    else if (shotType == 1) s += "B";
    return s;
}

std::string difficultyName(int difficulty) {
    static const char* names[] = {"Easy", "Normal", "Hard", "Lunatic", "Extra"};
    if (difficulty < 0 || difficulty > 4) return "?";
    return names[difficulty];
}
