#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct KeyDef {
    const char* name; // 表示名
    const char* csvName; // CSVの列名
    uint16_t mask;
    bool estimated; // キー割り当てが推定か
    bool isDirection;
};

inline const std::vector<KeyDef>& th12Keys() {
    static const std::vector<KeyDef> keys = {
        {"Shot 0x1", "shot", 0x1, false, false},
        {"Bomb 0x2", "bomb", 0x2, false, false},
        {"Focus 0x8*", "focus", 0x8, true, false},
        {"Up 0x10", "k10", 0x10, true, true},
        {"Down 0x20", "k20", 0x20, true, true},
        {"Left 0x40", "k40", 0x40, true, true},
        {"Right 0x80", "k80", 0x80, true, true},
        {"Skip 0x200*", "k200", 0x200, true, false},
        {"Key 0x400*", "k400", 0x400, true, false},
    };
    return keys;
}

// 東方紅魔郷・東方妖々夢・東方永夜抄・東方花映塚(キービットは同じ)。紅魔郷は解析済みソース(GensokyoClub/th06 の
// Global.hpp の TouhouButton、ReplayManager.cpp の記録対象マスク)で確定
inline const std::vector<KeyDef>& th06Keys() {
    static const std::vector<KeyDef> keys = {
        {"Shot 0x1", "shot", 0x1, false, false},
        {"Bomb 0x2", "bomb", 0x2, false, false},
        {"Focus 0x4", "focus", 0x4, false, false},
        {"Up 0x10", "up", 0x10, false, true},
        {"Down 0x20", "down", 0x20, false, true},
        {"Left 0x40", "left", 0x40, false, true},
        {"Right 0x80", "right", 0x80, false, true},
        {"Skip 0x100", "skip", 0x100, false, false},
    };
    return keys;
}

// 東方紅魔郷 New Classic。原作と同じ並び+0x8/0x100/0x200と推定
// (0x100はShotと、0x200はBombと常に同時に立つ。0x8はSkipと推定)
inline const std::vector<KeyDef>& th06ncKeys() {
    static const std::vector<KeyDef> keys = {
        {"Shot 0x1", "shot", 0x1, true, false},
        {"Bomb 0x2", "bomb", 0x2, true, false},
        {"Focus 0x4", "focus", 0x4, true, false},
        {"Skip 0x8*", "skip", 0x8, true, false},
        {"Up 0x10", "up", 0x10, true, true},
        {"Down 0x20", "down", 0x20, true, true},
        {"Left 0x40", "left", 0x40, true, true},
        {"Right 0x80", "right", 0x80, true, true},
        {"Key 0x100*", "k100", 0x100, true, false},
        {"Key 0x200*", "k200", 0x200, true, false},
    };
    return keys;
}

// ダブルスポイラー。入力が1バイトに詰められていて、方向が0x8から始まる
inline const std::vector<KeyDef>& th125Keys() {
    static const std::vector<KeyDef> keys = {
        {"Shot 0x1", "shot", 0x1, true, false},
        {"Bomb 0x2", "bomb", 0x2, true, false},
        {"Focus 0x4", "focus", 0x4, true, false},
        {"Up 0x8", "up", 0x8, true, true},
        {"Down 0x10", "down", 0x10, true, true},
        {"Left 0x20", "left", 0x20, true, true},
        {"Right 0x40", "right", 0x40, true, true},
        {"Skip 0x80", "skip", 0x80, true, false},
    };
    return keys;
}

// 妖精大戦争。0x1はチャージ(平均80フレーム長押し)、0x200はショット連射と推定
inline const std::vector<KeyDef>& th128Keys() {
    static const std::vector<KeyDef> keys = {
        {"Charge 0x1", "charge", 0x1, true, false},
        {"Bomb 0x2", "bomb", 0x2, true, false},
        {"Focus 0x8*", "focus", 0x8, true, false},
        {"Up 0x10", "up", 0x10, true, true},
        {"Down 0x20", "down", 0x20, true, true},
        {"Left 0x40", "left", 0x40, true, true},
        {"Right 0x80", "right", 0x80, true, true},
        {"Autofire 0x200*", "autofire", 0x200, true, false},
    };
    return keys;
}

// 東方神霊廟。th12と同じ並び+0x800(霊界発動キーと推定)
inline const std::vector<KeyDef>& th13Keys() {
    static const std::vector<KeyDef> keys = {
        {"Shot 0x1", "shot", 0x1, true, false},
        {"Bomb 0x2", "bomb", 0x2, true, false},
        {"Focus 0x8*", "focus", 0x8, true, false},
        {"Up 0x10", "up", 0x10, true, true},
        {"Down 0x20", "down", 0x20, true, true},
        {"Left 0x40", "left", 0x40, true, true},
        {"Right 0x80", "right", 0x80, true, true},
        {"Key 0x100*", "k100", 0x100, true, false},
        {"Skip 0x200*", "skip", 0x200, true, false},
        {"Key 0x400*", "k400", 0x400, true, false},
        {"Key 0x800*", "k800", 0x800, true, false},
    };
    return keys;
}

// 東方輝針城・東方紺珠伝。th13と同じ並びから霊界の0x800を除いたものと推定
inline const std::vector<KeyDef>& th14Keys() {
    static const std::vector<KeyDef> keys = {
        {"Shot 0x1", "shot", 0x1, true, false},
        {"Bomb 0x2", "bomb", 0x2, true, false},
        {"Focus 0x8*", "focus", 0x8, true, false},
        {"Up 0x10", "up", 0x10, true, true},
        {"Down 0x20", "down", 0x20, true, true},
        {"Left 0x40", "left", 0x40, true, true},
        {"Right 0x80", "right", 0x80, true, true},
        {"Key 0x100*", "k100", 0x100, true, false},
        {"Skip 0x200*", "skip", 0x200, true, false},
        {"Key 0x400*", "k400", 0x400, true, false},
    };
    return keys;
}

// 弾幕アマノジャク。th14と同じ並びで、Bombの位置がアイテム使用(Action)と推定
inline const std::vector<KeyDef>& th143Keys() {
    static const std::vector<KeyDef> keys = {
        {"Shot 0x1", "shot", 0x1, true, false},
        {"Action 0x2*", "action", 0x2, true, false},
        {"Focus 0x8*", "focus", 0x8, true, false},
        {"Up 0x10", "up", 0x10, true, true},
        {"Down 0x20", "down", 0x20, true, true},
        {"Left 0x40", "left", 0x40, true, true},
        {"Right 0x80", "right", 0x80, true, true},
        {"Key 0x100*", "k100", 0x100, true, false},
        {"Skip 0x200*", "skip", 0x200, true, false},
        {"Key 0x400*", "k400", 0x400, true, false},
    };
    return keys;
}

// 東方天空璋。th14と同じ並び+0x800(季節解放キーと推定)
inline const std::vector<KeyDef>& th16Keys() {
    static const std::vector<KeyDef> keys = {
        {"Shot 0x1", "shot", 0x1, true, false},
        {"Bomb 0x2", "bomb", 0x2, true, false},
        {"Focus 0x8*", "focus", 0x8, true, false},
        {"Up 0x10", "up", 0x10, true, true},
        {"Down 0x20", "down", 0x20, true, true},
        {"Left 0x40", "left", 0x40, true, true},
        {"Right 0x80", "right", 0x80, true, true},
        {"Key 0x100*", "k100", 0x100, true, false},
        {"Skip 0x200*", "skip", 0x200, true, false},
        {"Key 0x400*", "k400", 0x400, true, false},
        {"Release 0x800*", "release", 0x800, true, false},
    };
    return keys;
}

// 東方錦上京。Bombらしいビットが0x4(実サンプルで0x2は未出現)
inline const std::vector<KeyDef>& th20Keys() {
    static const std::vector<KeyDef> keys = {
        {"Shot 0x1", "shot", 0x1, true, false},
        {"Bomb 0x4*", "bomb", 0x4, true, false},
        {"Focus 0x8*", "focus", 0x8, true, false},
        {"Up 0x10", "up", 0x10, true, true},
        {"Down 0x20", "down", 0x20, true, true},
        {"Left 0x40", "left", 0x40, true, true},
        {"Right 0x80", "right", 0x80, true, true},
        {"Key 0x100*", "k100", 0x100, true, false},
        {"Skip 0x200*", "skip", 0x200, true, false},
        {"Key 0x400*", "k400", 0x400, true, false},
        {"Key 0x800*", "k800", 0x800, true, false},
    };
    return keys;
}

inline const std::vector<KeyDef>& keysForGame(const std::string& gameId) {
    if (gameId == "th06nc") return th06ncKeys();
    if (gameId == "th125") return th125Keys();
    if (gameId == "th128") return th128Keys();
    if (gameId == "th13" || gameId == "th18") return th13Keys();
    if (gameId == "th14" || gameId == "th15" || gameId == "th165" || gameId == "th17") return th14Keys();
    if (gameId == "th143") return th143Keys();
    if (gameId == "th16") return th16Keys();
    if (gameId == "th20") return th20Keys();
    if (gameId == "th06" || gameId == "th07" || gameId == "th08" || gameId == "th09" || gameId == "th095" || gameId == "th10") return th06Keys();
    return th12Keys();
}

// th07の各フレーム後半2バイトは入力ではなくイベント列。
// ビットの意味は th07再実装プロジェクト(AgentMystia/th07_web)の
// 逆コンパイル確認に基づく。0x100は未特定なので定義に入れていない
struct EventDef {
    const char* nameJa;
    const char* nameEn;
    const char* csvName;
    uint16_t mask;
};

inline const std::vector<EventDef>& th07Events() {
    static const std::vector<EventDef> events = {
        {"ボム成立", "Bomb", "evBomb", 0x1},
        {"被弾接触", "Player contact", "evContact", 0x2},
        {"ミス確定", "Miss", "evMiss", 0x4},
        {"森羅結界開始", "Border start", "evBorderStart", 0x8},
        {"結界ブレイク", "Border break", "evBorderBreak", 0x10},
        {"敵撃破", "Enemy kill", "evKill", 0x20},
        {"アイテム取得", "Item collect", "evItem", 0x40},
    };
    return events;
}

inline const std::vector<EventDef>& eventsForGame(const std::string& gameId) {
    static const std::vector<EventDef> none;
    return gameId == "th07" ? th07Events() : none;
}

// th12のUFOトークン枠の値(0=なし、1~3=色)の表示名。
// 値2=青・値3=緑は実プレイで確認済み。値1=赤は消去法で確定
inline const char* th12UfoTokenName(int value) {
    static const char* names[] = {"-", "赤", "青", "緑"};
    return (value >= 0 && value <= 3) ? names[value] : "?";
}

// 低速キーのマスク(ゲームで違う)
inline uint16_t focusMaskForGame(const std::string& gameId) {
    return (gameId == "th06nc" || gameId == "th06" || gameId == "th07" || gameId == "th08" || gameId == "th09" || gameId == "th095" || gameId == "th10" || gameId == "th125") ? 0x4 : 0x8;
}
