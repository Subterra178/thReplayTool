#include "core/xlsxExport.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <utility>
#include <vector>
#include "core/keyDefs.h"
#include "core/pathUtil.h"
#include "core/replayMeta.h"
#include "miniz.h"

namespace {
    std::string xmlEscape(const std::string& s) {
        std::string out;
        for (char c : s) {
            switch (c) {
            case '&': out += "&amp;";
                break;
            case '<': out += "&lt;";
                break;
            case '>': out += "&gt;";
                break;
            case '"': out += "&quot;";
                break;
            default: out += c;
            }
        }
        return out;
    }

    std::string colName(int index) {
        std::string s;
        for (int n = index; n >= 0; n = n / 26 - 1) s.insert(s.begin(), static_cast<char>('A' + n % 26));
        return s;
    }

    std::string num(double v) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%.10g", v);
        return buf;
    }

    std::string cellStr(const std::string& ref, const std::string& text, int style = 0) {
        return "<c r=\"" + ref + "\" s=\"" + std::to_string(style) + "\" t=\"inlineStr\"><is><t xml:space=\"preserve\">"
            +
            xmlEscape(text) + "</t></is></c>";
    }

    std::string cellNum(const std::string& ref, double v, int style = 0) {
        return "<c r=\"" + ref + "\" s=\"" + std::to_string(style) + "\"><v>" + num(v) + "</v></c>";
    }

    std::string cellFormula(const std::string& ref, const std::string& formula, double cached, int style = 0) {
        return "<c r=\"" + ref + "\" s=\"" + std::to_string(style) + "\"><f>" + xmlEscape(formula) + "</f><v>" +
            num(cached) + "</v></c>";
    }

    std::string cellFormulaStr(const std::string& ref, const std::string& formula, const std::string& cached) {
        return "<c r=\"" + ref + "\" t=\"str\"><f>" + xmlEscape(formula) + "</f><v>" + xmlEscape(cached) + "</v></c>";
    }

    const char* xmlHeader = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n";
    const char* mainNs = "http://schemas.openxmlformats.org/spreadsheetml/2006/main";

    std::string stylesXml() {
        return std::string(xmlHeader) +
            "<styleSheet xmlns=\"" + mainNs + "\">"
            "<numFmts count=\"1\"><numFmt numFmtId=\"164\" formatCode=\"0.000\"/></numFmts>"
            "<fonts count=\"4\">"
            "<font><sz val=\"10\"/><name val=\"Arial\"/></font>"
            "<font><b/><sz val=\"10\"/><color rgb=\"FFFFFFFF\"/><name val=\"Arial\"/></font>"
            "<font><sz val=\"10\"/><color rgb=\"FF0000FF\"/><name val=\"Arial\"/></font>"
            "<font><b/><sz val=\"12\"/><name val=\"Arial\"/></font>"
            "</fonts>"
            "<fills count=\"4\">"
            "<fill><patternFill patternType=\"none\"/></fill><fill><patternFill patternType=\"gray125\"/></fill>"
            "<fill><patternFill patternType=\"solid\"><fgColor rgb=\"FF305496\"/><bgColor indexed=\"64\"/></patternFill></fill>"
            "<fill><patternFill patternType=\"solid\"><fgColor rgb=\"FFFFFF00\"/><bgColor indexed=\"64\"/></patternFill></fill>"
            "</fills>"
            "<borders count=\"1\"><border><left/><right/><top/><bottom/><diagonal/></border></borders>"
            "<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>"
            "<cellXfs count=\"5\">"
            "<xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/>"
            "<xf numFmtId=\"0\" fontId=\"1\" fillId=\"2\" borderId=\"0\" xfId=\"0\" applyFont=\"1\" applyFill=\"1\" applyAlignment=\"1\"><alignment horizontal=\"center\"/></xf>"
            "<xf numFmtId=\"164\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyNumberFormat=\"1\"/>"
            "<xf numFmtId=\"0\" fontId=\"2\" fillId=\"3\" borderId=\"0\" xfId=\"0\" applyFont=\"1\" applyFill=\"1\"/>"
            "<xf numFmtId=\"0\" fontId=\"3\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyFont=\"1\"/>"
            "</cellXfs>"
            "<cellStyles count=\"1\"><cellStyle name=\"Normal\" xfId=\"0\" builtinId=\"0\"/></cellStyles>"
            "</styleSheet>";
    }

    std::string worksheetXml(const std::string& cols, const std::string& sheetData, bool freezeFirstRowCol,
                             const std::string& autoFilterRef) {
        std::string x = xmlHeader;
        x += std::string("<worksheet xmlns=\"") + mainNs + "\">";
        if (freezeFirstRowCol) {
            x +=
                "<sheetViews><sheetView workbookViewId=\"0\"><pane xSplit=\"1\" ySplit=\"1\" topLeftCell=\"B2\" activePane=\"bottomRight\" state=\"frozen\"/></sheetView></sheetViews>";
        }
        x += "<cols>" + cols + "</cols><sheetData>" + sheetData + "</sheetData>";
        if (!autoFilterRef.empty()) x += "<autoFilter ref=\"" + autoFilterRef + "\"/>";
        x += "</worksheet>";
        return x;
    }

    std::string colDef(int index1, double width) {
        return "<col min=\"" + std::to_string(index1) + "\" max=\"" + std::to_string(index1) + "\" width=\"" +
            num(width) + "\" customWidth=\"1\"/>";
    }
} // namespace

bool writeFramesXlsx(const ReplayData& data, const std::string& sourcePath, const std::string& outPath) {
    const size_t n = data.frames.size();
    const size_t fpsCount = data.fpsSamples.size();

    int modeFps = 60;
    if (fpsCount > 0) {
        std::map<int, int> counts;
        for (uint8_t v : data.fpsSamples) counts[v]++;
        modeFps = std::max_element(counts.begin(), counts.end(),
                                   [](const auto& a, const auto& b) { return a.second < b.second; })->first;
    }
    const double fps = modeFps;
    const std::vector<KeyDef>& keys = keysForGame(data.gameId);
    const std::vector<EventDef>& events = eventsForGame(data.gameId);

    // info
    std::string info;
    int row = 1;
    auto addRow = [&](const std::string& cells) {
        info += "<row r=\"" + std::to_string(row++) + "\">" + cells + "</row>";
    };
    addRow(cellStr("A1", "リプレイのフレーム別入力", 4));
    addRow(cellStr("A2", "ファイル") + cellStr("B2", sourcePath));
    addRow(cellStr("A3", "想定fps") + cellNum("B3", fps) + cellStr("C3", fpsCount > 0
        ? "初期値は記録FPSの最頻値。この値を変えると Frames の時刻列が再計算されます"
        : "この形式には記録FPSが無いため60。この値を変えると Frames の時刻列が再計算されます"));
    addRow(cellStr("A4", "フレーム数") + cellNum("B4", static_cast<double>(n)) +
           (data.frameCountExact ? std::string()
                                 : cellStr("C4", "終了フレームが記録されていないため、実際はこれ以上あります")));
    addRow("");
    addRow(cellStr("A6", "キービット", 1) + cellStr("B6", "意味", 1));
    for (const KeyDef& k : keys) {
        char mask[16];
        std::snprintf(mask, sizeof(mask), "0x%04X", k.mask);
        addRow(cellStr("A" + std::to_string(row), mask) + cellStr("B" + std::to_string(row),
                                                                  std::string(k.name) + (k.estimated ? "(推定)" : "")));
    }
    addRow("");
    addRow(cellStr("A" + std::to_string(row), "Held") + cellStr("B" + std::to_string(row), "そのフレームで押されているキー"));
    addRow(cellStr("A" + std::to_string(row), "Pressed") + cellStr("B" + std::to_string(row), "そのフレームで新たに押されたキー"));
    addRow(cellStr("A" + std::to_string(row), "Released") + cellStr("B" + std::to_string(row), "そのフレームで離されたキー"));
    addRow(cellStr("A" + std::to_string(row), "記録FPS") + cellStr("B" + std::to_string(row), fpsCount > 0
        ? "ゲームが30フレームごとに記録した値。実時間は 1/FPS の累積"
        : "この形式には記録FPSがありません。実時間は60fps換算"));
    {
        const ReplayMeta meta = parseReplayMeta(data.userInfo);
        addRow("");
        std::vector<std::pair<std::string, std::string>> items = {
            {"ゲーム", data.gameId},
            {"機体", displayChara(data.gameId, meta.chara)}, {"難易度", meta.rank}, {"進行", meta.progress}, {"名前", meta.name},
            {"日付", meta.date}, {"スコア", std::to_string(data.score)}, {"処理落ち率", meta.slowRate},
        };
        if (data.header.spellPracticeId >= 0) {
            items.push_back({"種別", "スペルプラクティス(スペルID " +
                                         std::to_string(data.header.spellPracticeId) + ")"});
        }
        if (meta.hasThprac || data.gameId == "th12") {
            items.push_back({"ThPrac", meta.hasThprac ? "v" + meta.thpracVersion : std::string("-")});
        }
        items.push_back({"ステージ", stageLabel(data)});
        items.push_back({"ステージ開始時のスコア", std::to_string(data.startScore)});
        if (data.hasEndScore) items.push_back({"ステージ終了時のスコア", std::to_string(data.endScore)});
        if (data.hasStageStartState) {
            if (data.gameId != "th128")
                items.push_back({"ステージ開始時の残機", std::to_string(data.startLives)});
            if (data.startLifePieces >= 0)
                items.push_back({"ステージ開始時の残機のかけら", std::to_string(data.startLifePieces)});
            if (data.gameId != "th09" && data.gameId != "th10" && data.gameId != "th11" && data.gameId != "th128")
                items.push_back({"ステージ開始時のボム", std::to_string(data.startBombs)});
            if (data.startBombPieces >= 0)
                items.push_back({"ステージ開始時のボムのかけら", std::to_string(data.startBombPieces)});
            if (data.gameId == "th09") {
                items.push_back({"対戦相手", data.opponentChara});
                items.push_back({"対戦相手のスコア", std::to_string(data.opponentScore)});
            } else if (data.gameId == "th10") {
                char powerBuf[16];
                std::snprintf(powerBuf, sizeof(powerBuf), "%.2f", data.startPower / 20.0);
                items.push_back({"ステージ開始時のパワー", powerBuf});
                items.push_back({"ステージ開始時の得点アイテムの価値", std::to_string(data.startPiv)});
            } else if (data.gameId == "th11") {
                char powerBuf[16];
                std::snprintf(powerBuf, sizeof(powerBuf), "%.2f", data.startPower / 20.0);
                items.push_back({"ステージ開始時のパワー", powerBuf});
                items.push_back({"ステージ開始時のグレイズ数", std::to_string(data.startGraze)});
                items.push_back({"ステージ開始時の得点アイテムの価値", std::to_string(data.startPiv)});
            } else if (data.gameId == "th13") {
                char powerBuf[16];
                std::snprintf(powerBuf, sizeof(powerBuf), "%.2f", data.startPower / 100.0);
                items.push_back({"ステージ開始時のパワー", powerBuf});
                items.push_back({"ステージ開始時の得点アイテムの価値", std::to_string(data.startPiv)});
                items.push_back({"ステージ開始時の霊界ゲージ", std::to_string(data.startTrance)});
            } else if (data.gameId == "th14" || data.gameId == "th15" || data.gameId == "th16" || data.gameId == "th17" || data.gameId == "th18" || data.gameId == "th20") {
                char powerBuf[16];
                std::snprintf(powerBuf, sizeof(powerBuf), "%.2f", data.startPower / 100.0);
                items.push_back({"ステージ開始時のパワー", powerBuf});
                items.push_back({"ステージ開始時のグレイズ数", std::to_string(data.startGraze)});
                items.push_back({"ステージ開始時の得点アイテムの価値", std::to_string(data.startPiv)});
            } else if (data.gameId == "th128") {
                char motBuf[16];
                std::snprintf(motBuf, sizeof(motBuf), "%.1f%%", data.startMotivation / 512.0);
                items.push_back({"ステージ開始時のやる気", motBuf});
                items.push_back({"ステージ開始時のグレイズ数", std::to_string(data.startGraze)});
            } else if (data.gameId == "th12") {
                char powerBuf[16];
                std::snprintf(powerBuf, sizeof(powerBuf), "%.2f", data.startPower / 100.0);
                items.push_back({"ステージ開始時のパワー", powerBuf});
                items.push_back({"ステージ開始時のグレイズ数", std::to_string(data.startGraze)});
                items.push_back({"ステージ開始時の得点アイテムの価値", std::to_string(data.startPiv)});
                items.push_back({"ステージ開始時のUFOトークン",
                                 std::string(th12UfoTokenName(data.startUfoTokens[0])) + "/" +
                                 th12UfoTokenName(data.startUfoTokens[1]) + "/" +
                                 th12UfoTokenName(data.startUfoTokens[2])});
            } else {
                items.push_back({"ステージ開始時のパワー", std::to_string(data.startPower)});
                items.push_back({"ステージ開始時のランク", std::to_string(data.startRank)});
                items.push_back({"ステージ開始時の得点アイテム数", std::to_string(data.startPointItems)});
                if (data.startYoukaiGauge > -10001) {
                    char gaugeBuf[16];
                    std::snprintf(gaugeBuf, sizeof(gaugeBuf), "%.2f", data.startYoukaiGauge / 100.0);
                    items.push_back({"ステージ開始時の妖怪ゲージ", gaugeBuf});
                    items.push_back({"ステージ開始時のグレイズ数", std::to_string(data.startGraze)});
                    items.push_back({"ステージ開始時の得点アイテムの価値", std::to_string(data.startPiv)});
                    items.push_back({"ステージ開始時の時刻", std::to_string(data.startClock)});
                }
            }
            if (data.startCherry >= 0) {
                items.push_back({"ステージ開始時の桜点", std::to_string(data.startCherry)});
                items.push_back({"ステージ開始時の桜点の上限", std::to_string(data.startCherryMax)});
                items.push_back({"ステージ開始時のグレイズ数", std::to_string(data.startGraze)});
                items.push_back({"ステージ開始時の得点アイテムの価値", std::to_string(data.startPiv)});
            }
        }
        for (const EventDef& e : events) {
            size_t count = 0;
            for (const FrameInput& f : data.frames) if (f.events & e.mask) ++count;
            items.push_back({std::string("イベント発生フレーム数(") + e.nameJa + ")", std::to_string(count)});
        }
        for (const auto& it : items) {
            addRow(cellStr("A" + std::to_string(row), it.first) + cellStr(
                "B" + std::to_string(row), it.second.empty() ? "-" : it.second));
        }
    }
    const std::string infoXml = worksheetXml(colDef(1, 18) + colDef(2, 60) + colDef(3, 40), info, false, "");

    // Frames
    std::vector<std::string> heads = {"Frame", "Time(s)", "Held", "Held(hex)", "Pressed", "Released"};
    for (const KeyDef& k : keys) heads.push_back(k.name);
    if (!events.empty()) {
        heads.push_back("Events");
        heads.push_back("Events(hex)");
        for (const EventDef& e : events) heads.push_back(e.nameJa);
    }
    heads.push_back("方向キー数");
    heads.push_back("総キー数");
    heads.push_back("記録FPS");
    heads.push_back("実時間(s)");
    const int keyCol0 = 6; // キー列の先頭(G列)
    const int eventsCol = keyCol0 + static_cast<int>(keys.size());
    const int eventCol0 = eventsCol + 2;
    const int dirCountCol = events.empty() ? eventsCol : eventCol0 + static_cast<int>(events.size());
    const int totalCol = dirCountCol + 1;
    const int fpsCol = totalCol + 1;
    const int realTimeCol = fpsCol + 1;
    // 方向キー列の範囲(SUM用)。方向キーは連続して並んでいる前提
    int dirColFirst = -1;
    int dirColLast = -1;
    for (size_t b = 0; b < keys.size(); ++b) {
        if (!keys[b].isDirection) continue;
        if (dirColFirst < 0) dirColFirst = keyCol0 + static_cast<int>(b);
        dirColLast = keyCol0 + static_cast<int>(b);
    }
    std::string frames;
    frames.reserve(n * 700);
    {
        std::string cells;
        for (size_t c = 0; c < heads.size(); ++c) cells += cellStr(colName(static_cast<int>(c)) + "1", heads[c], 1);
        frames += "<row r=\"1\">" + cells + "</row>";
    }
    double realTime = 0.0;
    for (size_t i = 0; i < n; ++i) {
        const FrameInput& f = data.frames[i];
        const std::string r = std::to_string(i + 2);
        const std::string rp = std::to_string(i + 1);
        const size_t chunk = i / 30;
        const double fpsValue = chunk < fpsCount ? data.fpsSamples[chunk] : 60.0;
        std::string cells;
        cells += cellNum("A" + r, static_cast<double>(i));
        cells += cellFormula("B" + r, "A" + r + "/Info!$B$3", i / fps, 2);
        cells += cellNum("C" + r, f.held);
        char hex[8];
        std::snprintf(hex, sizeof(hex), "%04X", f.held);
        cells += cellFormulaStr("D" + r, "DEC2HEX(C" + r + ",4)", hex);
        cells += cellNum("E" + r, f.pressed);
        cells += cellNum("F" + r, f.released);
        int total = 0;
        int dirCount = 0;
        for (size_t b = 0; b < keys.size(); ++b) {
            const int v = (f.held & keys[b].mask) ? 1 : 0;
            total += v;
            if (keys[b].isDirection) dirCount += v;
            cells += cellFormula(colName(keyCol0 + static_cast<int>(b)) + r,
                                 "MOD(INT($C" + r + "/" + std::to_string(keys[b].mask) + "),2)", v);
        }
        if (!events.empty()) {
            cells += cellNum(colName(eventsCol) + r, f.events);
            std::snprintf(hex, sizeof(hex), "%04X", f.events);
            cells += cellFormulaStr(colName(eventsCol + 1) + r, "DEC2HEX(" + colName(eventsCol) + r + ",4)", hex);
            for (size_t b = 0; b < events.size(); ++b) {
                const int v = (f.events & events[b].mask) ? 1 : 0;
                cells += cellFormula(colName(eventCol0 + static_cast<int>(b)) + r,
                                     "MOD(INT($" + colName(eventsCol) + r + "/" + std::to_string(events[b].mask) + "),2)", v);
            }
        }
        const std::string dirCol = colName(dirCountCol);
        const std::string totCol = colName(totalCol);
        const std::string fpsColName = colName(fpsCol);
        const std::string rtCol = colName(realTimeCol);
        cells += cellFormula(dirCol + r,
                             "SUM(" + colName(dirColFirst) + r + ":" + colName(dirColLast) + r + ")", dirCount);
        cells += cellFormula(totCol + r,
                             "SUM(" + colName(keyCol0) + r + ":" +
                                 colName(keyCol0 + static_cast<int>(keys.size()) - 1) + r + ")",
                             total);
        if (fpsCount > 0) {
            cells += cellFormula(
                fpsColName + r, "INDEX(FPS!$B$2:$B$" + std::to_string(fpsCount + 1) + ",INT(A" + r + "/30)+1)",
                fpsValue);
        }
        else {
            cells += cellNum(fpsColName + r, fpsValue);
        }
        if (i == 0) cells += cellNum(rtCol + r, 0.0, 2);
        else cells += cellFormula(rtCol + r,
                                  rtCol + std::to_string(i + 1) + "+1/" + fpsColName + std::to_string(i + 1),
                                  realTime, 2);
        realTime += 1.0 / fpsValue;
        (void)rp;
        frames += "<row r=\"" + r + "\">" + cells + "</row>";
    }
    std::string frameCols;
    for (size_t c = 0; c < heads.size(); ++c) {
        double width = 9.0;
        if (c == 0) width = 8.0;
        else if (c == 1) width = 12.0;
        else if (c == 3) width = 10.0;
        else if (static_cast<int>(c) >= dirCountCol) width = 10.0;
        frameCols += colDef(static_cast<int>(c) + 1, width);
    }
    const std::string framesXml = worksheetXml(frameCols, frames, true,
                                               "A1:" + colName(realTimeCol) + std::to_string(n + 1));

    // FPS
    std::string fpsRows;
    {
        std::string cells = cellStr("A1", "区間(30フレーム単位)", 1) + cellStr("B1", "記録FPS", 1) + cellStr("C1", "開始フレーム", 1);
        fpsRows += "<row r=\"1\">" + cells + "</row>";
    }
    for (size_t k = 0; k < fpsCount; ++k) {
        const std::string r = std::to_string(k + 2);
        fpsRows += "<row r=\"" + r + "\">" + cellNum("A" + r, static_cast<double>(k + 1)) + cellNum(
                "B" + r, data.fpsSamples[k]) +
            cellFormula("C" + r, "(A" + r + "-1)*30", static_cast<double>(k * 30)) + "</row>";
    }
    const std::string fpsXml = worksheetXml(colDef(1, 20) + colDef(2, 10) + colDef(3, 12), fpsRows, false, "");

    // パッケージ
    const std::string contentTypes = std::string(xmlHeader) +
        "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
        "<Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>"
        "<Override PartName=\"/xl/worksheets/sheet1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>"
        "<Override PartName=\"/xl/worksheets/sheet2.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>"
        "<Override PartName=\"/xl/worksheets/sheet3.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>"
        "<Override PartName=\"/xl/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/>"
        "</Types>";
    const std::string rootRels = std::string(xmlHeader) +
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"xl/workbook.xml\"/>"
        "</Relationships>";
    const std::string workbook = std::string(xmlHeader) +
        "<workbook xmlns=\"" + mainNs +
        "\" xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"
        "<sheets><sheet name=\"Info\" sheetId=\"1\" r:id=\"rId1\"/><sheet name=\"Frames\" sheetId=\"2\" r:id=\"rId2\"/><sheet name=\"FPS\" sheetId=\"3\" r:id=\"rId3\"/></sheets>"
        "<calcPr calcId=\"191029\" fullCalcOnLoad=\"1\"/></workbook>";
    const std::string workbookRels = std::string(xmlHeader) +
        "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
        "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"worksheets/sheet1.xml\"/>"
        "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"worksheets/sheet2.xml\"/>"
        "<Relationship Id=\"rId3\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"worksheets/sheet3.xml\"/>"
        "<Relationship Id=\"rId4\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/>"
        "</Relationships>";

    mz_zip_archive zip;
    std::memset(&zip, 0, sizeof(zip));
    if (!mz_zip_writer_init_heap(&zip, 0, 0)) return false;
    auto add = [&](const char* name, const std::string& body) {
        return mz_zip_writer_add_mem(&zip, name, body.data(), body.size(), MZ_DEFAULT_COMPRESSION) != 0;
    };
    bool ok = add("[Content_Types].xml", contentTypes) && add("_rels/.rels", rootRels) &&
        add("xl/workbook.xml", workbook) && add("xl/_rels/workbook.xml.rels", workbookRels) &&
        add("xl/styles.xml", stylesXml()) && add("xl/worksheets/sheet1.xml", infoXml) &&
        add("xl/worksheets/sheet2.xml", framesXml) && add("xl/worksheets/sheet3.xml", fpsXml);
    void* buf = nullptr;
    size_t size = 0;
    if (ok) ok = mz_zip_writer_finalize_heap_archive(&zip, &buf, &size) != 0;
    if (ok) {
        std::ofstream out(pathFromUtf8(outPath), std::ios::binary);
        ok = static_cast<bool>(out);
        if (ok) out.write(static_cast<const char*>(buf), static_cast<std::streamsize>(size));
        ok = ok && static_cast<bool>(out);
    }
    mz_zip_writer_end(&zip);
    if (buf) mz_free(buf);
    return ok;
}
