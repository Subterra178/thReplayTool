#include "core/replayMeta.h"
#include <cstring>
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

namespace {
    // ゲームごとの機体。対応作品を増やすときはここに1行足す
    struct GameChara {
        const char* gameId;
        std::vector<const char*> names; // 日本語名(charaIndex順)
        std::vector<const char*> rawNames; // ユーザーデータ等の英字名
        std::vector<const char*> shotNames; // 機体種別の接尾辞(shotType順)
    };

    const GameChara& charaTableForGame(const std::string& gameId) {
        static const std::vector<GameChara> tables = {
            {"th06nc", {"霊夢", "魔理沙"}, {"Reimu", "Marisa"}, {"A", "B"}},
            {"th06", {"霊夢", "魔理沙"}, {"Reimu", "Marisa"}, {"A", "B"}},
            {"th07", {"霊夢", "魔理沙", "咲夜"}, {"Reimu", "Marisa", "Sakuya"}, {"A", "B"}},
            {"th08", {"霊夢＆紫", "魔理沙＆アリス", "咲夜＆レミリア", "妖夢＆幽々子",
                      "霊夢", "紫", "魔理沙", "アリス", "咲夜", "レミリア", "妖夢", "幽々子"},
                     {"ReimuYukari", "MarisaAlice", "SakuyaRemilia", "YoumuYuyuko",
                      "Reimu", "Yukari", "Marisa", "Alice", "Sakuya", "Remilia", "Youmu", "Yuyuko"},
                     {""}},
            {"th09", {"霊夢", "魔理沙", "咲夜", "妖夢", "鈴仙", "チルノ", "リリカ", "メルラン",
                      "ルナサ", "ミスティア", "てゐ", "文", "小町", "映姫"},
                     {"Reimu", "Marisa", "Sakuya", "Youmu", "Reisen", "Cirno", "Lyrica", "Merlin",
                      "Lunasa", "Mystia", "Tewi", "Aya", "Komachi", "Shikieiki"},
                     {""}},
            {"th095", {"文"}, {"Aya"}, {""}},
            {"th125", {"文", "はたて"}, {"Aya", "Hatate"}, {""}},
            {"th128", {"チルノ"}, {"Cirno"}, {""}},
            {"th13", {"霊夢", "魔理沙", "早苗", "妖夢"}, {"Reimu", "Marisa", "Sanae", "Youmu"}, {""}},
            {"th14", {"霊夢", "魔理沙", "咲夜"}, {"Reimu", "Marisa", "Sakuya"}, {"A", "B"}},
            {"th143", {"正邪"}, {"Seija"}, {""}},
            {"th15", {"霊夢", "魔理沙", "早苗", "鈴仙"}, {"Reimu", "Marisa", "Sanae", "Reisen"}, {""}},
            {"th16", {"霊夢", "チルノ", "文", "魔理沙"}, {"Reimu", "Cirno", "Aya", "Marisa"}, {"(春)", "(夏)", "(秋)", "(冬)"}},
            {"th165", {"菫子"}, {"Sumireko"}, {""}},
            {"th17", {"霊夢", "魔理沙", "妖夢"}, {"Reimu", "Marisa", "Youmu"}, {"W", "O", "E"}},
            {"th18", {"霊夢", "魔理沙", "咲夜", "早苗"}, {"Reimu", "Marisa", "Sakuya", "Sanae"}, {""}},
            {"th20", {"霊夢", "魔理沙", "早苗", "藍"}, {"Reimu", "Marisa", "Sanae", "Ran"}, {""}},
            {"th10", {"霊夢", "魔理沙"}, {"Reimu", "Marisa"}, {"A", "B", "C"}},
            {"th11", {"霊夢", "魔理沙"}, {"Reimu", "Marisa"}, {"A", "B", "C"}},
            {"th12", {"霊夢", "魔理沙", "早苗"}, {"Reimu", "Marisa", "Sanae"}, {"A", "B"}},
        };
        for (const GameChara& t : tables) if (gameId == t.gameId) return t;
        return tables.back();
    }
}

std::string displayChara(const std::string& gameId, const std::string& chara) {
    const GameChara& t = charaTableForGame(gameId);
    for (size_t i = 0; i < t.rawNames.size(); ++i) {
        for (const char* shot : t.shotNames) {
            if (chara == std::string(t.rawNames[i]) + shot) return std::string(t.names[i]) + shot;
            if (chara == std::string(t.rawNames[i]) + " " + shot) return std::string(t.names[i]) + shot;
        }
        if (chara == t.rawNames[i]) return t.names[i];
    }
    return chara;
}

std::string headerCharaName(const std::string& gameId, int charaIndex, int shotType) {
    const GameChara& t = charaTableForGame(gameId);
    if (charaIndex < 0 || charaIndex >= static_cast<int>(t.names.size())) return "?";
    std::string s = t.names[static_cast<size_t>(charaIndex)];
    if (shotType >= 0 && shotType < static_cast<int>(t.shotNames.size())) s += t.shotNames[static_cast<size_t>(shotType)];
    return s;
}

std::string difficultyName(const std::string& gameId, int difficulty) {
    if (gameId == "th13" && difficulty == 5) return "Overdrive";
    return difficultyName(difficulty);
}

std::string difficultyName(int difficulty) {
    static const char* names[] = {"Easy", "Normal", "Hard", "Lunatic", "Extra", "Phantasm"};
    if (difficulty < 0 || difficulty > 5) return "?";
    return names[difficulty];
}

std::string extractThpracLine(const std::vector<uint8_t>& file) {
    // thpracの保存形式(thpracソースのReplaySaveParamで確認):
    // - th08以降: ユーザーデータのUSERチャンクとして末尾に追加。
    //   チャンク本文が "PRAC" + JSON
    // - th06/th07: ファイル末尾に JSON(4バイト境界まで0埋め) + u32サイズ + "PRAC"
    // どちらも "PRAC{...}" の1行に整えて返す
    static const char needle[] = "PRAC{";
    if (file.size() >= sizeof(needle) - 1) {
        for (size_t i = 0; i + sizeof(needle) - 1 <= file.size(); ++i) {
            if (std::memcmp(file.data() + i, needle, sizeof(needle) - 1) != 0) continue;
            int depth = 0;
            for (size_t end = i + 4; end < file.size(); ++end) {
                if (file[end] == '{') ++depth;
                else if (file[end] == '}' && --depth == 0) {
                    return "\n" + std::string(file.begin() + static_cast<std::ptrdiff_t>(i),
                                       file.begin() + static_cast<std::ptrdiff_t>(end + 1)) + "\n";
                }
            }
            return "";
        }
    }
    if (file.size() > 8 && std::memcmp(file.data() + file.size() - 4, "PRAC", 4) == 0) {
        const size_t sizeOff = file.size() - 8;
        const uint32_t paramSize = static_cast<uint32_t>(file[sizeOff]) |
            (static_cast<uint32_t>(file[sizeOff + 1]) << 8) |
            (static_cast<uint32_t>(file[sizeOff + 2]) << 16) |
            (static_cast<uint32_t>(file[sizeOff + 3]) << 24);
        if (paramSize > 0 && paramSize < 512 && paramSize + 8 <= file.size()) {
            const size_t jsonOff = file.size() - 8 - paramSize;
            if (file[jsonOff] == '{') {
                std::string json(file.begin() + static_cast<std::ptrdiff_t>(jsonOff),
                                 file.begin() + static_cast<std::ptrdiff_t>(jsonOff + paramSize));
                while (!json.empty() && json.back() == '\0') json.pop_back();
                return "\nPRAC" + json + "\n";
            }
        }
    }
    return "";
}
