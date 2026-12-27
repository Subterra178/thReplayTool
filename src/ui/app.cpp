#include "ui/app.h"
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <iterator>
#include "core/csvExport.h"
#include "core/pathUtil.h"
#include "core/xlsxExport.h"
#include "core/replayParser.h"
#include "implot.h"
#include "ui/nativeMenu.h"

namespace {
    std::string fmt(const char* format, ...) {
        char buf[512];
        va_list args;
        va_start(args, format);
        std::vsnprintf(buf, sizeof(buf), format, args);
        va_end(args);
        return buf;
    }

    void openCallback(void* userdata, const char* const* fileList, int /*filter*/) {
        if (!fileList || !fileList[0]) return;
        static_cast<App*>(userdata)->postOpenPath(fileList[0]);
    }

    void exportCallback(void* userdata, const char* const* fileList, int /*filter*/) {
        if (!fileList || !fileList[0]) return;
        static_cast<App*>(userdata)->postExportPath(fileList[0]);
    }

    void exportXlsxCallback(void* userdata, const char* const* fileList, int /*filter*/) {
        if (!fileList || !fileList[0]) return;
        static_cast<App*>(userdata)->postExportXlsxPath(fileList[0]);
    }

    ImU32 rowColor(size_t index) {
        static const ImU32 colors[] = {
            IM_COL32(214, 96, 28, 255), IM_COL32(192, 40, 40, 255), IM_COL32(140, 80, 200, 255),
            IM_COL32(30, 120, 210, 255), IM_COL32(20, 150, 100, 255), IM_COL32(196, 150, 0, 255),
            IM_COL32(90, 160, 30, 255), IM_COL32(110, 110, 110, 255), IM_COL32(80, 80, 160, 255),
        };
        return colors[index % (sizeof(colors) / sizeof(colors[0]))];
    }

    void applyPlotWheelZoom(float& scrollFrame, float& pxPerFrame, float plotW, float frameCount, float& visibleSpan,
                            const ImVec2& plotMin, const ImVec2& plotSize) {
        ImGuiIO& io = ImGui::GetIO();
        if (io.MouseWheel == 0.0f || plotSize.x <= 0.0f || plotSize.y <= 0.0f ||
            !ImGui::IsMouseHoveringRect(plotMin, ImVec2(plotMin.x + plotSize.x, plotMin.y + plotSize.y)))
            return;

        const float mouseRatio = std::clamp((io.MousePos.x - plotMin.x) / plotSize.x, 0.0f, 1.0f);
        const float mouseFrame = scrollFrame + mouseRatio * visibleSpan;
        pxPerFrame = std::clamp(pxPerFrame * std::pow(1.15f, io.MouseWheel), 0.02f, 80.0f);
        visibleSpan = plotW / pxPerFrame;
        scrollFrame = mouseFrame - mouseRatio * visibleSpan;
        scrollFrame = std::clamp(scrollFrame, 0.0f, std::max(0.0f, frameCount - visibleSpan));
    }
}

App::App(SDL_Window* window) : window_(window) {
}

App::~App() {
    shutdown();
}

void App::shutdown() {
    if (nativeMenu_) nativeMenu_->shutdown();
    nativeMenu_.reset();
}

void App::setInitialView(float startFrame, float pxPerFrame) {
    hasInitialView_ = true;
    initialViewStart_ = startFrame;
    initialViewPx_ = pxPerFrame;
}

void App::postOpenPath(const std::string& path) {
    std::lock_guard<std::mutex> lock(pendingMutex_);
    pendingOpen_ = path;
}

void App::postExportPath(const std::string& path) {
    std::lock_guard<std::mutex> lock(pendingMutex_);
    pendingExport_ = path;
}

void App::postExportXlsxPath(const std::string& path) {
    std::lock_guard<std::mutex> lock(pendingMutex_);
    pendingExportXlsx_ = path;
}

void App::processPending() {
    std::string openPath;
    std::string exportPath;
    std::string exportXlsxPath;
    {
        std::lock_guard<std::mutex> lock(pendingMutex_);
        openPath.swap(pendingOpen_);
        exportPath.swap(pendingExport_);
        exportXlsxPath.swap(pendingExportXlsx_);
    }
    if (!openPath.empty()) loadFile(openPath);
    if (!exportPath.empty() && activeDoc_) {
        if (!writeFramesCsv(activeDoc_->data, exportPath)) loadError_ = std::string(
            tr("ひゅい!?CSVを書き出せませんでした: ", "Could not write CSV: ")) + exportPath;
    }
    if (!exportXlsxPath.empty() && activeDoc_) {
        if (!writeFramesXlsx(activeDoc_->data, activeDoc_->path, exportXlsxPath)) loadError_ = std::string(
            tr("ひゅい!?xlsxを書き出せませんでした: ", "Could not write xlsx: ")) + exportXlsxPath;
    }
}

bool App::loadFile(const std::string& path) {
    for (const std::unique_ptr<Doc>& d : docs_) {
        if (d->path == path) {
            selectDocId_ = d->id;
            return true;
        }
    }
    std::ifstream in(pathFromUtf8(path), std::ios::binary);
    if (!in) {
        loadError_ = std::string(tr("ファイルを開けません: ", "Cannot open: ")) + path;
        return false;
    }
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    ParseResult r = parseReplay(bytes);
    if (!r.ok) {
        loadError_ = pathFromUtf8(path).filename().u8string() + ": " + r.error;
        return false;
    }
    loadError_.clear();

    auto doc = std::make_unique<Doc>();
    doc->id = nextDocId_++;
    doc->path = path;
    doc->name = pathFromUtf8(path).filename().u8string();
    doc->stages = std::move(r.stages);
    doc->meta = parseReplayMeta(doc->stages.front().userInfo);
    selectStage(*doc, initialStage_);
    if (hasInitialView_) {
        doc->scrollFrame = initialViewStart_;
        doc->pxPerFrame = initialViewPx_;
        doc->needFit = false;
        hasInitialView_ = false;
    }
    selectDocId_ = doc->id;
    SDL_SetWindowTitle(window_, ("thReplayViewer - " + doc->name).c_str());
    docs_.push_back(std::move(doc));
    return true;
}

void App::selectStage(Doc& doc, int index) {
    index = std::clamp(index, 0, static_cast<int>(doc.stages.size()) - 1);
    doc.stageIndex = index;
    doc.data = doc.stages[static_cast<size_t>(index)];
    doc.rows.clear();
    for (const KeyDef& def : keysForGame(doc.data.gameId)) doc.rows.push_back(
        {def, extractRuns(doc.data.frames, def.mask)});
    doc.realTime = cumulativeRealTime(doc.data);
    doc.manualEnd = static_cast<int>(doc.data.frames.size());
    doc.useManualEnd = false;
    doc.needFit = true;
    doc.scrollFrame = 0.0f;
}

uint32_t App::analysisEnd(const Doc& doc) const {
    if (doc.useManualEnd) return static_cast<uint32_t>(std::clamp<int>(doc.manualEnd, 0,
                                                                       static_cast<int>(doc.data.frames.size())));
    return static_cast<uint32_t>(doc.data.frames.size());
}

ImGuiTabItemFlags App::tabFlags(const char* id) const {
    return (frameCounter_ < 3 && initialTab_ == id) ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
}

void App::showOpenDialog() {
    static const SDL_DialogFileFilter filters[] = {
        {"Replay (*.rpy)", "rpy"},
        {"All files", "*"},
    };
    SDL_ShowOpenFileDialog(openCallback, this, window_, filters, 2, nullptr, true);
}

void App::showExportDialog() {
    static const SDL_DialogFileFilter filters[] = {{"CSV (*.csv)", "csv"}};
    SDL_ShowSaveFileDialog(exportCallback, this, window_, filters, 1, "frames.csv");
}

void App::showExportXlsxDialog() {
    static const SDL_DialogFileFilter filters[] = {{"Excel (*.xlsx)", "xlsx"}};
    SDL_ShowSaveFileDialog(exportXlsxCallback, this, window_, filters, 1, "frames.xlsx");
}

void App::drawMenuBar() {
    if (!ImGui::BeginMainMenuBar()) return;
    if (ImGui::BeginMenu(tr("ファイル", "File"))) {
        if (ImGui::MenuItem(tr("開く...", "Open..."), "Ctrl+O")) showOpenDialog();
        if (ImGui::MenuItem(tr("タブを閉じる", "Close tab"), "Ctrl+W", false, activeDoc_ != nullptr)) activeDoc_->open =
            false;
        ImGui::Separator();
        if (ImGui::MenuItem(tr("フレームデータをCSVに書き出す...", "Export frames to CSV..."), nullptr, false,
                            activeDoc_ != nullptr)) showExportDialog();
        if (ImGui::MenuItem(tr("フレームデータをExcelに書き出す...", "Export frames to Excel..."), nullptr, false,
                            activeDoc_ != nullptr)) showExportXlsxDialog();
        ImGui::EndMenu();
    }
    ImGui::EndMainMenuBar();
}

void App::drawToolbar() {
    ImGui::TextDisabled("%s", tr("(複数のファイルを開くとタブで切り替え, 比較タブで並べて見られます)",
                                 "(Open several files: one tab each, plus a Compare tab)"));
}

void App::initializeNativeMenu() {
    nativeMenu_ = std::make_unique<NativeMenu>(window_, japanese_, [this](NativeMenu::Command command) {
        switch (command) {
        case NativeMenu::Command::Open:
            showOpenDialog();
            break;
        case NativeMenu::Command::CloseTab:
            if (activeDoc_) activeDoc_->open = false;
            break;
        case NativeMenu::Command::ExportCsv:
            if (activeDoc_) showExportDialog();
            break;
        case NativeMenu::Command::ExportXlsx:
            if (activeDoc_) showExportXlsxDialog();
            break;
        }
    });
}

void App::drawDocument() {
    Doc& d = *cur_;
    if (d.stages.size() > 1) {
        ImGui::TextUnformatted(tr("ステージ:", "Stage:"));
        for (size_t i = 0; i < d.stages.size(); ++i) {
            ImGui::SameLine();
            const std::string label = stageLabel(d.stages[i]) + "##stage" +
                std::to_string(i);
            if (ImGui::RadioButton(label.c_str(), d.stageIndex == static_cast<int>(i))) selectStage(
                d, static_cast<int>(i));
        }
    }
    drawRangeControls();
    if (!ImGui::BeginTabBar("tabs")) return;
    if (ImGui::BeginTabItem(tr("概要・統計", "Summary"), nullptr, tabFlags("info"))) {
        drawInfoTab();
        ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem(tr("タイムライン", "Timeline"), nullptr, tabFlags("timeline"))) {
        drawTimelineTab();
        ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem(tr("押している長さ", "Press widths"), nullptr, tabFlags("width"))) {
        drawWidthTab();
        ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem(tr("フレームあたりの入力数", "Inputs per frame"), nullptr, tabFlags("window"))) {
        drawWindowTab();
        ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem(tr("FPS", "FPS"), nullptr, tabFlags("fps"))) {
        drawFpsTab();
        ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem(tr("フレームデータ", "Frame data"), nullptr, tabFlags("raw"))) {
        drawRawTab();
        ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
}

void App::drawFrame() {
    processPending();
    if (!nativeMenu_) initializeNativeMenu();
    nativeMenu_->processEvents();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_O)) showOpenDialog();
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_W) && activeDoc_) activeDoc_->open = false;
    nativeMenu_->update(activeDoc_ != nullptr);
    if (!nativeMenu_->isActive()) drawMenuBar();

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
    ImGui::Begin("##root", nullptr, flags);

    drawToolbar();
    if (!loadError_.empty()) ImGui::TextColored(ImVec4(0.8f, 0.0f, 0.0f, 1.0f), "%s", loadError_.c_str());

    if (docs_.empty()) {
        ImGui::Dummy(ImVec2(0, 20));
        ImGui::TextWrapped("%s", tr("リプレイファイル(.rpy)をこのウィンドウにドロップ(東方紅魔郷 / 東方妖々夢 / 東方永夜抄 / 東方花映塚 / 東方文花帖 / 東方風神録 / 東方地霊殿 / 東方星蓮船 / ダブルスポイラー / 妖精大戦争 / 東方神霊廟)",
                                    "Drop replay files (.rpy) onto this window (th06 / th06nc / th07 / th08 / th09 / th095 / th10 / th11 / th12 / th125 / th128 / th13 / th14 / th143 / th15 / th16 / th165 / th17 / th18 / th20)."));
    }
    else if (ImGui::BeginTabBar("docs", ImGuiTabBarFlags_FittingPolicyScroll)) {
        for (const std::unique_ptr<Doc>& up : docs_) {
            Doc* d = up.get();
            const ImGuiTabItemFlags f = selectDocId_ == d->id ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
            const std::string label = d->name + "###doc" + std::to_string(d->id);
            if (ImGui::BeginTabItem(label.c_str(), &d->open, f)) {
                activeDoc_ = d;
                cur_ = d;
                ImGui::PushID(d->id);
                drawDocument();
                ImGui::PopID();
                ImGui::EndTabItem();
            }
        }
        if (docs_.size() >= 2 && ImGui::BeginTabItem(tr("比較", "Compare"), nullptr, tabFlags("compare"))) {
            drawCompareTab();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    selectDocId_ = -1;
    ImGui::End();

    for (size_t i = 0; i < docs_.size();) {
        if (!docs_[i]->open) {
            if (activeDoc_ == docs_[i].get()) activeDoc_ = nullptr;
            if (cur_ == docs_[i].get()) cur_ = nullptr;
            docs_.erase(docs_.begin() + static_cast<std::ptrdiff_t>(i));
        }
        else {
            ++i;
        }
    }
    if (!activeDoc_ && !docs_.empty()) activeDoc_ = docs_.back().get();
    ++frameCounter_;
}

void App::drawRangeControls() {
    ImGui::Checkbox(tr("終端を手で指定", "Manual end"), &cur_->useManualEnd);
    if (cur_->useManualEnd) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(110);
        ImGui::InputInt(tr("終端フレーム", "End frame"), &cur_->manualEnd);
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%s", fmt(tr("集計範囲: 0〜%u フレーム", "Range: 0..%u frames"), analysisEnd(*cur_)).c_str());
}

std::vector<App::StatRow> App::buildMetaRows(const Doc& doc) const {
    const ReplayMeta& m = doc.meta;
    std::vector<StatRow> rows;
    std::string chara = displayChara(doc.data.gameId, m.chara);
    if (chara != m.chara && !m.chara.empty()) chara += " (" + m.chara + ")";
    rows.push_back({
        tr("ゲーム", "Game"),
        doc.data.gameId == "th06nc" ? tr("東方紅魔郷 New Classic (th06nc)", "Embodiment of Scarlet Devil: New Classic (th06nc)")
        : doc.data.gameId == "th06" ? tr("東方紅魔郷 (th06)", "Embodiment of Scarlet Devil (th06)")
        : doc.data.gameId == "th07" ? tr("東方妖々夢 (th07)", "Perfect Cherry Blossom (th07)")
        : doc.data.gameId == "th08" ? tr("東方永夜抄 (th08)", "Imperishable Night (th08)")
        : doc.data.gameId == "th09" ? tr("東方花映塚 (th09)", "Phantasmagoria of Flower View (th09)")
        : doc.data.gameId == "th095" ? tr("東方文花帖 (th095)", "Shoot the Bullet (th095)")
        : doc.data.gameId == "th10" ? tr("東方風神録 (th10)", "Mountain of Faith (th10)")
        : doc.data.gameId == "th11" ? tr("東方地霊殿 (th11)", "Subterranean Animism (th11)")
        : doc.data.gameId == "th12" ? tr("東方星蓮船 (th12)", "Undefined Fantastic Object (th12)")
        : doc.data.gameId == "th125" ? tr("ダブルスポイラー (th125)", "Double Spoiler (th125)")
        : doc.data.gameId == "th128" ? tr("妖精大戦争 (th128)", "Fairy Wars (th128)")
        : doc.data.gameId == "th13" ? tr("東方神霊廟 (th13)", "Ten Desires (th13)")
        : doc.data.gameId == "th14" ? tr("東方輝針城 (th14)", "Double Dealing Character (th14)")
        : doc.data.gameId == "th143" ? tr("弾幕アマノジャク (th143)", "Impossible Spell Card (th143)")
        : doc.data.gameId == "th15" ? tr("東方紺珠伝 (th15)", "Legacy of Lunatic Kingdom (th15)")
        : doc.data.gameId == "th16" ? tr("東方天空璋 (th16)", "Hidden Star in Four Seasons (th16)")
        : doc.data.gameId == "th165" ? tr("秘封ナイトメアダイアリー (th165)", "Violet Detector (th165)")
        : doc.data.gameId == "th17" ? tr("東方鬼形獣 (th17)", "Wily Beast and Weakest Creature (th17)")
        : doc.data.gameId == "th18" ? tr("東方虹龍洞 (th18)", "Unconnected Marketeers (th18)")
        : doc.data.gameId == "th20" ? tr("東方錦上京 (th20)", "Fossilized Wonders (th20)")
                                    : doc.data.gameId
    });
    rows.push_back({tr("機体", "Character"), chara.empty() ? "-" : chara});
    rows.push_back({tr("難易度", "Difficulty"), m.rank.empty() ? "-" : m.rank});
    rows.push_back({tr("進行", "Progress"), m.progress.empty() ? "-" : m.progress});
    if (doc.data.header.spellPracticeId >= 0) {
        rows.push_back({tr("種別", "Type"),
                        fmt(tr("スペルプラクティス(スペルID %d)", "Spell Practice (spell ID %d)"),
                            doc.data.header.spellPracticeId)});
    }
    rows.push_back({tr("名前", "Name"), m.name.empty() ? "-" : m.name});
    rows.push_back({tr("日付", "Date"), m.date.empty() ? "-" : m.date});
    rows.push_back({tr("スコア", "Score"), std::to_string(doc.data.score)});
    rows.push_back({tr("処理落ち率", "Slow rate"), m.slowRate.empty() ? "-" : m.slowRate});
    if (m.hasThprac || doc.data.gameId == "th12") {
        if (m.hasThprac && m.pracMode == 0) {
            rows.push_back({
                "ThPrac", fmt(tr("v%s(通常プレイ。ズレ修正用データ付き)",
                                 "v%s (vanilla run, desync-fix data attached)"),
                              m.thpracVersion.c_str())
            });
        }
        else if (m.hasThprac) {
            rows.push_back({
                "ThPrac", fmt(tr("v%s(stage %d / section %d / phase %d / 残機%d ボム%d パワー%d)",
                                 "v%s (stage %d / section %d / phase %d / life %d bomb %d power %d)"),
                              m.thpracVersion.c_str(), m.pracStage, m.pracSection, m.pracPhase, m.pracLife, m.pracBomb,
                              m.pracPower)
            });
        }
        else {
            rows.push_back({"ThPrac", "-"});
        }
    }
    const ReplayHeaderInfo& h = doc.data.header;
    rows.push_back({
        tr("ヘッダの値(機体 / 難易度 / ステージ数)", "Header (character / difficulty / stages)"),
        fmt("%s / %s / %d", headerCharaName(doc.data.gameId, h.charaIndex, h.shotType).c_str(), difficultyName(doc.data.gameId, h.difficulty).c_str(),
            h.stageCount)
    });
    const std::string stageLabel = ::stageLabel(doc.data);
    std::string stageShown = fmt(tr("%s(開始時のスコア %llu、%zu%s フレーム)", "%s (start score %llu, %zu%s frames)"),
                                 stageLabel.c_str(), (unsigned long long)doc.data.startScore, doc.data.frames.size(),
                                 doc.data.frameCountExact ? "" : tr("以上", "+"));
    if (doc.data.hasEndScore) {
        stageShown += fmt(tr("、終了時のスコア %llu", ", end score %llu"), (unsigned long long)doc.data.endScore);
    }
    rows.push_back({tr("表示中のステージ", "Stage shown"), stageShown});
    if (doc.data.hasStageStartState) {
        if (doc.data.gameId == "th09") {
            rows.push_back({
                tr("ステージ開始時の状態", "State at stage start"),
                fmt(tr("残機%d / 対戦相手 %s(スコア %llu)",
                       "lives %d / opponent %s (score %llu)"),
                    doc.data.startLives, doc.data.opponentChara.c_str(), (unsigned long long)doc.data.opponentScore)
            });
        } else if (doc.data.gameId == "th10") {
            rows.push_back({
                tr("ステージ開始時の状態", "State at stage start"),
                fmt(tr("残機%d / パワー%.2f / 得点アイテムの価値%d",
                       "lives %d / power %.2f / point item value %d"),
                    doc.data.startLives, doc.data.startPower / 20.0, doc.data.startPiv)
            });
        } else if (doc.data.gameId == "th11") {
            rows.push_back({
                tr("ステージ開始時の状態", "State at stage start"),
                fmt(tr("残機%d(かけら%d) / パワー%.2f / グレイズ%d / 得点アイテムの価値%d",
                       "lives %d (pieces %d) / power %.2f / graze %d / point item value %d"),
                    doc.data.startLives, doc.data.startLifePieces, doc.data.startPower / 20.0,
                    doc.data.startGraze, doc.data.startPiv)
            });
        } else if (doc.data.gameId == "th13") {
            rows.push_back({
                tr("ステージ開始時の状態", "State at stage start"),
                fmt(tr("残機%d(かけら%d) / ボム%d(かけら%d) / パワー%.2f / 得点アイテムの価値%d / 霊界%d",
                       "lives %d (pieces %d) / bombs %d (pieces %d) / power %.2f / point item value %d / trance %d"),
                    doc.data.startLives, doc.data.startLifePieces, doc.data.startBombs,
                    doc.data.startBombPieces, doc.data.startPower / 100.0, doc.data.startPiv,
                    doc.data.startTrance)
            });
        } else if (doc.data.gameId == "th14" || doc.data.gameId == "th15" || doc.data.gameId == "th16" || doc.data.gameId == "th17" || doc.data.gameId == "th18" || doc.data.gameId == "th20") {
            rows.push_back({
                tr("ステージ開始時の状態", "State at stage start"),
                fmt(tr("残機%d(かけら%d) / ボム%d(かけら%d) / パワー%.2f / グレイズ%d / 得点アイテムの価値%d",
                       "lives %d (pieces %d) / bombs %d (pieces %d) / power %.2f / graze %d / point item value %d"),
                    doc.data.startLives, doc.data.startLifePieces, doc.data.startBombs,
                    doc.data.startBombPieces, doc.data.startPower / 100.0, doc.data.startGraze,
                    doc.data.startPiv)
            });
        } else if (doc.data.gameId == "th128") {
            rows.push_back({
                tr("ステージ開始時の状態", "State at stage start"),
                fmt(tr("やる気%.1f%% / グレイズ%d",
                       "motivation %.1f%% / graze %d"),
                    doc.data.startMotivation / 512.0, doc.data.startGraze)
            });
        } else if (doc.data.gameId == "th12") {
            rows.push_back({
                tr("ステージ開始時の状態", "State at stage start"),
                fmt(tr("残機%d(かけら%d) / ボム%d(かけら%d) / パワー%.2f / グレイズ%d / 得点アイテムの価値%d / UFOトークン %s/%s/%s",
                       "lives %d (pieces %d) / bombs %d (pieces %d) / power %.2f / graze %d / point item value %d / UFO tokens %s/%s/%s"),
                    doc.data.startLives, doc.data.startLifePieces, doc.data.startBombs,
                    doc.data.startBombPieces, doc.data.startPower / 100.0, doc.data.startGraze,
                    doc.data.startPiv, th12UfoTokenName(doc.data.startUfoTokens[0]),
                    th12UfoTokenName(doc.data.startUfoTokens[1]),
                    th12UfoTokenName(doc.data.startUfoTokens[2]))
            });
        } else {
            rows.push_back({
                tr("ステージ開始時の状態", "State at stage start"),
                fmt(tr("残機%d / ボム%d / パワー%d / ランク%d / 得点アイテム%d",
                       "lives %d / bombs %d / power %d / rank %d / point items %d"),
                    doc.data.startLives, doc.data.startBombs, doc.data.startPower, doc.data.startRank,
                    doc.data.startPointItems)
            });
        }
        if (doc.data.startYoukaiGauge > -10001) {
            rows.push_back({
                tr("ステージ開始時の妖怪ゲージなど", "Youkai gauge etc. at stage start"),
                fmt(tr("妖怪ゲージ%.2f / グレイズ%d / 得点アイテムの価値%d / 時刻%d",
                       "youkai gauge %.2f / graze %d / point item value %d / clock %d"),
                    doc.data.startYoukaiGauge / 100.0, doc.data.startGraze, doc.data.startPiv,
                    doc.data.startClock)
            });
        }
        if (doc.data.startCherry >= 0) {
            rows.push_back({
                tr("ステージ開始時の桜点など", "Cherry etc. at stage start"),
                fmt(tr("桜点%d/%d / グレイズ%d / 得点アイテムの価値%d",
                       "cherry %d/%d / graze %d / point item value %d"),
                    doc.data.startCherry, doc.data.startCherryMax, doc.data.startGraze, doc.data.startPiv)
            });
        }
    }
    return rows;
}

std::vector<App::StatRow> App::buildStats(const Doc& doc) const {
    const uint32_t end = analysisEnd(doc);
    auto runsOf = [&](uint16_t mask) -> const std::vector<Run>* {
        for (const KeyRow& r : doc.rows) if (r.def.mask == mask) return &r.runs;
        return nullptr;
    };

    std::vector<uint32_t> widths;
    for (const KeyRow& r : doc.rows) {
        if (!r.def.isDirection) continue;
        for (const Run& run : r.runs) {
            if (run.start >= end) break;
            widths.push_back(run.length);
        }
    }
    std::sort(widths.begin(), widths.end());
    const size_t taps = widths.size();
    size_t c1 = 0, c2 = 0, c4 = 0;
    for (uint32_t w : widths) {
        if (w == 1) ++c1;
        if (w == 2) ++c2;
        if (w <= 4) ++c4;
    }
    auto pct = [&](size_t c) { return taps ? 100.0 * static_cast<double>(c) / static_cast<double>(taps) : 0.0; };

    std::vector<StatRow> rows;
    rows.push_back({
        tr("集計範囲", "Range"), fmt(tr("0〜%u フレーム(全 %zu)", "0..%u frames (of %zu)"), end, doc.data.frames.size())
    });
    rows.push_back({tr("方向キーの押し回数", "Direction key presses"), fmt("%zu", taps)});
    rows.push_back({
        tr("押している長さ 1 / 2 / 4以下", "Width 1f / 2f / <=4f"),
        fmt("%zu (%.1f%%) / %zu (%.1f%%) / %zu (%.1f%%)", c1, pct(c1), c2, pct(c2), c4, pct(c4))
    });
    rows.push_back({tr("押している長さの中央値", "Median width"), taps ? fmt(tr("%u フレーム", "%u frames"), widths[taps / 2]) : "-"});

    for (uint32_t w : {15u, 21u, 30u, 60u}) {
        WindowMax best;
        const char* bestKey = "";
        for (const KeyRow& r : doc.rows) {
            if (!r.def.isDirection) continue;
            const WindowMax m = maxPressesInWindow(collectStarts({&r.runs}, end), w);
            if (m.count > best.count) {
                best = m;
                bestKey = r.def.name;
            }
        }
        rows.push_back({
            fmt(tr("同じキーを %u フレーム内に押した最大回数", "Max presses of one key in %u frames"), w),
            fmt(tr("%u 回(%s、開始フレーム %u)", "%u (%s, from frame %u)"), best.count, bestKey, best.startFrame)
        });
    }

    uint32_t minInterval = 0;
    for (const KeyRow& r : doc.rows) {
        if (!r.def.isDirection) continue;
        const uint32_t v = minPressInterval(r.runs, end);
        if (v && (minInterval == 0 || v < minInterval)) minInterval = v;
    }
    rows.push_back({
        tr("同じキーの押し始め間隔の最小", "Shortest interval between presses of one key"),
        minInterval ? fmt(tr("%u フレーム", "%u frames"), minInterval) : "-"
    });

    const uint32_t opposite = countOppositeFrames(doc.data.frames, 0x10, 0x20, end) + countOppositeFrames(
        doc.data.frames, 0x40, 0x80, end);
    rows.push_back({tr("反対方向の同時押しのフレーム数", "Frames with opposite directions held"), fmt("%u", opposite)});

    ReversalStats rev;
    const std::vector<Run>* r10 = runsOf(0x10);
    const std::vector<Run>* r20 = runsOf(0x20);
    const std::vector<Run>* r40 = runsOf(0x40);
    const std::vector<Run>* r80 = runsOf(0x80);
    if (r10 && r20 && r40 && r80) {
        const std::pair<const std::vector<Run>*, const std::vector<Run>*> pairs[] = {
            {r10, r20}, {r20, r10}, {r40, r80}, {r80, r40}
        };
        for (const auto& p : pairs) {
            const ReversalStats st = reversalStats(*p.first, *p.second, end, 6);
            rev.total += st.total;
            rev.overlap += st.overlap;
            rev.gap0 += st.gap0;
            rev.gap1 += st.gap1;
        }
    }
    rows.push_back({
        tr("逆方向への切り替え(離してから6フレーム以内)", "Direction reversals (within 6 frames of release)"),
        fmt(tr("%u 回(重なり %u / 同じフレーム %u / 1フレーム後 %u)", "%u (overlap %u / same frame %u / 1 frame later %u)"),
            rev.total, rev.overlap, rev.gap0, rev.gap1)
    });

    const uint16_t focusMask = focusMaskForGame(doc.data.gameId);
    uint32_t focusPresses = 0;
    for (const KeyRow& r : doc.rows) {
        if (r.def.mask != focusMask) continue;
        for (const Run& run : r.runs) if (run.start < end) ++focusPresses;
    }
    rows.push_back({
        fmt(tr("低速キー(0x%X)の押し直し回数", "Focus key (0x%X) presses"), focusMask), fmt("%u", focusPresses)
    });

    for (const EventDef& e : eventsForGame(doc.data.gameId)) {
        uint32_t count = 0;
        for (uint32_t i = 0; i < end && i < doc.data.frames.size(); ++i) {
            if (doc.data.frames[i].events & e.mask) ++count;
        }
        rows.push_back({
            fmt(tr("イベント発生フレーム数(%s)", "Event frames (%s)"), tr(e.nameJa, e.nameEn)),
            fmt(tr("%u フレーム", "%u frames"), count)
        });
    }

    if (!doc.data.fpsSamples.empty()) {
        std::map<int, int> counts;
        for (uint8_t v : doc.data.fpsSamples) counts[v]++;
        const auto mode = std::max_element(counts.begin(), counts.end(), [](const auto& a, const auto& b) {
            return a.second < b.second;
        });
        const auto mm = std::minmax_element(doc.data.fpsSamples.begin(), doc.data.fpsSamples.end());
        rows.push_back({
            tr("記録FPS(最小 / 最大 / 最頻値)", "Recorded FPS (min / max / mode)"),
            fmt("%d / %d / %d", *mm.first, *mm.second, mode->first)
        });
    }
    else {
        rows.push_back({tr("記録FPS(最小 / 最大 / 最頻値)", "Recorded FPS (min / max / mode)"), "-"});
    }
    return rows;
}

void App::drawInfoTab() {
    const Doc& d = *cur_;
    ImGui::SeparatorText(tr("基本情報", "Basic info"));
    if (ImGui::BeginTable(
        "meta", 2, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn(tr("項目", "Item"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn(tr("値", "Value"), ImGuiTableColumnFlags_WidthStretch, 3.0f);
        for (const StatRow& r : buildMetaRows(d)) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(r.first.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(r.second.c_str());
        }
        ImGui::EndTable();
    }
    if (d.stages.size() > 1) {
        ImGui::Dummy(ImVec2(0, 6));
        ImGui::SeparatorText(tr("ステージ一覧", "Stages"));
        if (ImGui::BeginTable("stageList", 5,
                              ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn(tr("ステージ", "Stage"));
            ImGui::TableSetupColumn(tr("フレーム数(実時間)", "Frames (real time)"));
            ImGui::TableSetupColumn(tr("開始時のスコア", "Score at start"));
            ImGui::TableSetupColumn(tr("終了時のスコア", "Score at end"));
            ImGui::TableSetupColumn(tr("記録FPS(最小〜最大)", "Recorded FPS (min-max)"));
            ImGui::TableHeadersRow();
            for (const ReplayData& s : d.stages) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(stageLabel(s).c_str());
                ImGui::TableNextColumn();
                ImGui::Text(
                    "%s", fmt(tr("%zu%s(%.1f秒)", "%zu%s (%.1f s)"), s.frames.size(),
                              s.frameCountExact ? "" : tr("以上", "+"), cumulativeRealTime(s).back()).c_str());
                ImGui::TableNextColumn();
                ImGui::Text("%llu", (unsigned long long)s.startScore);
                ImGui::TableNextColumn();
                if (s.hasEndScore) ImGui::Text("%llu", (unsigned long long)s.endScore);
                else ImGui::TextUnformatted("-");
                ImGui::TableNextColumn();
                if (s.fpsSamples.empty()) {
                    ImGui::TextUnformatted("-");
                }
                else {
                    const auto mm = std::minmax_element(s.fpsSamples.begin(), s.fpsSamples.end());
                    ImGui::Text("%d - %d", *mm.first, *mm.second);
                }
            }
            ImGui::EndTable();
        }
    }
    ImGui::Dummy(ImVec2(0, 6));
    ImGui::Text("%s: %s    %s: %llu", tr("ゲーム", "Game"), d.data.gameId.c_str(), tr("スコア(ヘッダ)", "Score (header)"),
                (unsigned long long)d.data.score);
    if (d.data.fpsSamples.empty()) {
        ImGui::Text("%s", fmt(tr("フレーム数: %zu%s(%.1f秒 @60fps。記録FPSは無い形式です)",
                                 "Frames: %zu%s (%.1f s @60fps; no recorded FPS in this format)"),
                              d.data.frames.size(), d.data.frameCountExact ? "" : tr("以上", "+"),
                              d.data.frames.size() / 60.0).c_str());
    }
    else {
        ImGui::Text("%s", fmt(tr("フレーム数: %zu(%.1f秒 @60fps)   記録FPSから積んだ実時間: %.2f秒",
                                 "Frames: %zu (%.1f s @60fps)   Real time from recorded FPS: %.2f s"),
                              d.data.frames.size(), d.data.frames.size() / 60.0, d.realTime.back()).c_str());
    }
    for (const std::string& w : d.data.warnings) ImGui::TextColored(ImVec4(0.8f, 0.4f, 0.0f, 1.0f), "%s %s",
                                                                    tr("警告:", "Warning:"), w.c_str());

    ImGui::Dummy(ImVec2(0, 6));
    ImGui::SeparatorText(tr("統計", "Statistics"));
    ImGui::TextDisabled("%s", (d.data.gameId == "th06" || d.data.gameId == "th07" || d.data.gameId == "th08")
        ? tr("集計範囲は上の手動終端チェックで切り替え。キー割り当ては解析済みソースで確定",
             "Range follows the manual-end checkbox above. Key mapping is confirmed from the decompiled source")
        : tr("集計範囲は上の手動終端チェックで切り替え。反対方向のペア(0x10と0x20、0x40と0x80)は推定",
             "Range follows the manual-end checkbox above. Opposite-direction pairs (0x10/0x20, 0x40/0x80) are inferred"));
    const std::vector<StatRow> rows = buildStats(d);
    if (ImGui::BeginTable(
        "stats", 2, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn(tr("項目", "Item"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn(tr("値", "Value"), ImGuiTableColumnFlags_WidthStretch, 2.0f);
        ImGui::TableHeadersRow();
        for (const StatRow& r : rows) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(r.first.c_str());
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(r.second.c_str());
        }
        ImGui::EndTable();
    }

    ImGui::Dummy(ImVec2(0, 6));
    ImGui::SeparatorText(tr("ユーザーデータ", "User data"));
    ImGui::BeginChild("userText", ImVec2(0, 0), ImGuiChildFlags_Borders);
    ImGui::TextWrapped("%s", d.data.userInfo.c_str());
    ImGui::EndChild();
}

void App::drawCompareTab() {
    ImGui::TextDisabled("%s", tr("開いているリプレイの統計を並べて表示します(各リプレイの集計範囲の設定が使われます)",
                                 "Statistics of all open replays side by side (each uses its own range setting)"));
    std::vector<std::vector<StatRow>> all;
    for (const std::unique_ptr<Doc>& d : docs_) {
        std::vector<StatRow> rows = buildMetaRows(*d);
        const std::vector<StatRow> stats = buildStats(*d);
        rows.insert(rows.end(), stats.begin(), stats.end());
        all.push_back(std::move(rows));
    }
    const int cols = static_cast<int>(docs_.size()) + 1;
    if (!ImGui::BeginTable("compare", cols,
                           ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollX |
                           ImGuiTableFlags_SizingFixedFit)) return;
    ImGui::TableSetupScrollFreeze(1, 1);
    ImGui::TableSetupColumn(tr("項目", "Item"), ImGuiTableColumnFlags_WidthFixed, 330.0f);
    for (const std::unique_ptr<Doc>& d : docs_) ImGui::TableSetupColumn(
        (d->name + "##c" + std::to_string(d->id)).c_str(), ImGuiTableColumnFlags_WidthFixed, 380.0f);
    ImGui::TableHeadersRow();
    // ゲームが違うと項目の顔ぶれが変わるので、項目名でそろえる
    std::vector<std::string> labels;
    for (const std::vector<StatRow>& rows : all) {
        for (const StatRow& r : rows) {
            if (std::find(labels.begin(), labels.end(), r.first) == labels.end()) labels.push_back(r.first);
        }
    }
    for (const std::string& label : labels) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(label.c_str());
        for (const std::vector<StatRow>& rows : all) {
            ImGui::TableNextColumn();
            const auto it = std::find_if(rows.begin(), rows.end(),
                                         [&](const StatRow& r) { return r.first == label; });
            ImGui::TextUnformatted(it == rows.end() ? "-" : it->second.c_str());
        }
    }
    ImGui::EndTable();
}

void App::drawTimelineTab() {
    const float labelW = 120.0f;
    const float rowH = 26.0f;
    const float axisH = 30.0f;
    const uint32_t frameCount = static_cast<uint32_t>(cur_->data.frames.size());
    const std::vector<EventDef>& eventDefs = eventsForGame(cur_->data.gameId);

    ImGui::TextDisabled("%s", tr("ホイール: ズーム / ドラッグ: 移動 / 帯にマウスを乗せると開始と長さを表示。* は推定のキー割り当て",
                                 "Wheel: zoom / drag: pan / hover a bar for start and width. * = estimated key mapping"));
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float canvasW = std::max(avail.x, 200.0f);
    const float plotW = canvasW - labelW;

    auto zoomAroundCenter = [&](float factor) {
        const float center = cur_->scrollFrame + plotW / cur_->pxPerFrame * 0.5f;
        cur_->pxPerFrame = std::clamp(cur_->pxPerFrame * factor, 0.02f, 80.0f);
        cur_->scrollFrame = center - plotW / cur_->pxPerFrame * 0.5f;
    };
    if (ImGui::Button(tr("全体表示", "Fit all"))) cur_->needFit = true;
    ImGui::SameLine();
    if (ImGui::Button(tr("終了地点へ", "Go to end"))) cur_->scrollFrame = static_cast<float>(analysisEnd(*cur_)) - 60.0f;
    ImGui::SameLine();
    if (ImGui::Button("-")) zoomAroundCenter(1.0f / 1.5f);
    ImGui::SameLine();
    if (ImGui::Button("+")) zoomAroundCenter(1.5f);
    ImGui::SameLine();
    ImGui::Text("%s", fmt(tr("倍率: %.2f px/フレーム", "Zoom: %.2f px/frame"), cur_->pxPerFrame).c_str());
    {
        const float span = plotW / cur_->pxPerFrame;
        const float maxScroll = std::max(1.0f, static_cast<float>(frameCount) - span);
        ImGui::SetNextItemWidth(-1);
        ImGui::SliderFloat("##scrollSlider", &cur_->scrollFrame, 0.0f, maxScroll,
                           tr("表示の開始フレーム %.0f", "view starts at frame %.0f"));
    }
    const ImVec2 canvasSize(canvasW,
                            axisH + rowH * static_cast<float>(cur_->rows.size() + eventDefs.size()));
    const ImVec2 p0 = ImGui::GetCursorScreenPos();

    if (cur_->needFit) {
        cur_->pxPerFrame = std::max(0.02f, plotW / static_cast<float>(std::max<uint32_t>(1, frameCount)));
        cur_->scrollFrame = 0.0f;
        cur_->needFit = false;
    }

    ImGui::InvisibleButton("##timeline", canvasSize, ImGuiButtonFlags_MouseButtonLeft);
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    ImGuiIO& io = ImGui::GetIO();
    const float x0 = p0.x + labelW;

    if (hovered && io.MouseWheel != 0.0f) {
        const float mouseFrame = cur_->scrollFrame + (io.MousePos.x - x0) / cur_->pxPerFrame;
        cur_->pxPerFrame = std::clamp(cur_->pxPerFrame * std::pow(1.15f, io.MouseWheel), 0.02f, 80.0f);
        cur_->scrollFrame = mouseFrame - (io.MousePos.x - x0) / cur_->pxPerFrame;
    }
    if (active && io.MouseDelta.x != 0.0f) cur_->scrollFrame -= io.MouseDelta.x / cur_->pxPerFrame;
    float visibleSpan = plotW / cur_->pxPerFrame;
    cur_->scrollFrame = std::clamp(cur_->scrollFrame, 0.0f,
                                   std::max(0.0f, static_cast<float>(frameCount) - visibleSpan));

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float x1 = p0.x + canvasW;
    const float yRows = p0.y + axisH;
    dl->AddRectFilled(p0, ImVec2(x1, p0.y + canvasSize.y), IM_COL32(255, 255, 255, 255));
    for (size_t r = 0; r < cur_->rows.size() + eventDefs.size(); ++r) {
        const float y = yRows + rowH * static_cast<float>(r);
        if (r % 2 == 0) dl->AddRectFilled(ImVec2(p0.x, y), ImVec2(x1, y + rowH), IM_COL32(244, 244, 244, 255));
        const char* label = r < cur_->rows.size()
                                ? cur_->rows[r].def.name
                                : tr(eventDefs[r - cur_->rows.size()].nameJa,
                                     eventDefs[r - cur_->rows.size()].nameEn);
        dl->AddText(ImVec2(p0.x + 6, y + 5), IM_COL32(0, 0, 0, 255), label);
    }

    dl->PushClipRect(ImVec2(x0, p0.y), ImVec2(x1, p0.y + canvasSize.y), true);

    // 目盛り
    static const float steps[] = {1, 2, 5, 10, 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000};
    float step = steps[0];
    for (float s : steps) {
        step = s;
        if (s * cur_->pxPerFrame >= 70.0f) break;
    }
    const float firstTick = std::floor(cur_->scrollFrame / step) * step;
    for (float f = firstTick; f <= cur_->scrollFrame + visibleSpan + step; f += step) {
        const float x = x0 + (f - cur_->scrollFrame) * cur_->pxPerFrame;
        dl->AddLine(ImVec2(x, p0.y + 4), ImVec2(x, p0.y + canvasSize.y), IM_COL32(205, 205, 205, 255));
        const uint32_t fi = static_cast<uint32_t>(std::max(0.0f, f));
        const double sec = fi < cur_->realTime.size() ? cur_->realTime[fi] : 0.0;
        const std::string label = fmt("%u", fi);
        dl->AddText(ImVec2(x + 3, p0.y + 2), IM_COL32(40, 40, 40, 255), label.c_str());
        const std::string secLabel = fmt("%.2fs", sec);
        dl->AddText(ImVec2(x + 3, p0.y + 15), IM_COL32(120, 120, 120, 255), secLabel.c_str());
    }

    // 押している区間
    const float visStart = cur_->scrollFrame;
    const float visEnd = cur_->scrollFrame + visibleSpan;
    for (size_t r = 0; r < cur_->rows.size(); ++r) {
        const std::vector<Run>& runs = cur_->rows[r].runs;
        const float y = yRows + rowH * static_cast<float>(r);
        auto it = std::lower_bound(runs.begin(), runs.end(), visStart,
                                   [](const Run& a, float v) { return static_cast<float>(a.start + a.length) < v; });
        for (; it != runs.end() && static_cast<float>(it->start) <= visEnd; ++it) {
            const float xa = x0 + (static_cast<float>(it->start) - cur_->scrollFrame) * cur_->pxPerFrame;
            float xb = x0 + (static_cast<float>(it->start + it->length) - cur_->scrollFrame) * cur_->pxPerFrame;
            if (xb - xa < 1.0f) xb = xa + 1.0f;
            dl->AddRectFilled(ImVec2(xa, y + 4), ImVec2(xb, y + rowH - 4), rowColor(r));
        }
    }

    // イベント(th07)の発生フレームに印を付ける
    if (!eventDefs.empty()) {
        const uint32_t first = static_cast<uint32_t>(std::max(0.0f, std::floor(visStart)));
        const uint32_t last = std::min(frameCount, static_cast<uint32_t>(std::ceil(visEnd)) + 1);
        for (uint32_t i = first; i < last; ++i) {
            const uint16_t ev = cur_->data.frames[i].events;
            if (!ev) continue;
            const float x = x0 + (static_cast<float>(i) - cur_->scrollFrame) * cur_->pxPerFrame;
            for (size_t e = 0; e < eventDefs.size(); ++e) {
                if (!(ev & eventDefs[e].mask)) continue;
                const float y = yRows + rowH * static_cast<float>(cur_->rows.size() + e);
                dl->AddRectFilled(ImVec2(x, y + 4), ImVec2(x + std::max(2.0f, cur_->pxPerFrame), y + rowH - 4),
                                  rowColor(cur_->rows.size() + e));
            }
        }
    }

    // 手動で指定した集計終端
    if (cur_->useManualEnd) {
        const uint32_t endFrame = analysisEnd(*cur_);
        const float xEnd = x0 + (static_cast<float>(endFrame) - cur_->scrollFrame) * cur_->pxPerFrame;
        if (endFrame < frameCount) {
            dl->AddRectFilled(ImVec2(std::max(xEnd, x0), p0.y + axisH), ImVec2(x1, p0.y + canvasSize.y),
                              IM_COL32(0, 0, 0, 28));
        }
        dl->AddLine(ImVec2(xEnd, p0.y), ImVec2(xEnd, p0.y + canvasSize.y), IM_COL32(230, 130, 0, 255), 2.0f);
    }
    dl->PopClipRect();

    // ホバー表示
    if (hovered && io.MousePos.x >= x0) {
        const int f = static_cast<int>(std::floor(cur_->scrollFrame + (io.MousePos.x - x0) / cur_->pxPerFrame));
        const int r = static_cast<int>(std::floor((io.MousePos.y - yRows) / rowH));
        if (f >= 0 && f < static_cast<int>(frameCount)) {
            dl->AddLine(ImVec2(io.MousePos.x, p0.y + axisH), ImVec2(io.MousePos.x, p0.y + canvasSize.y),
                        IM_COL32(0, 0, 0, 70));
            ImGui::BeginTooltip();
            ImGui::Text("%s", fmt(tr("フレーム %d  (%.3f秒)  held=0x%04X", "Frame %d  (%.3f s)  held=0x%04X"),
                                  f, cur_->realTime[f], cur_->data.frames[f].held).c_str());
            if (cur_->data.frames[f].events) {
                std::string names;
                for (const EventDef& e : eventDefs) {
                    if (!(cur_->data.frames[f].events & e.mask)) continue;
                    if (!names.empty()) names += " / ";
                    names += tr(e.nameJa, e.nameEn);
                }
                if (!names.empty()) ImGui::Text("%s", fmt(tr("イベント: %s", "Events: %s"), names.c_str()).c_str());
            }
            if (r >= 0 && r < static_cast<int>(cur_->rows.size())) {
                const std::vector<Run>& runs = cur_->rows[r].runs;
                auto it = std::lower_bound(runs.begin(), runs.end(), static_cast<float>(f),
                                           [](const Run& a, float v) {
                                               return static_cast<float>(a.start + a.length) <= v;
                                           });
                if (it != runs.end() && static_cast<int>(it->start) <= f) {
                    const size_t chunk = static_cast<size_t>(it->start) / 30;
                    const int fps = chunk < cur_->data.fpsSamples.size() ? cur_->data.fpsSamples[chunk] : 60;
                    ImGui::Separator();
                    ImGui::Text("%s", fmt(tr("%s: 開始 %u / 長さ %u フレーム(約%.0f ms @%dfps)",
                                             "%s: start %u / width %u frames (~%.0f ms @%dfps)"),
                                          cur_->rows[r].def.name, it->start, it->length, it->length * 1000.0 / fps,
                                          fps).c_str());
                }
            }
            ImGui::EndTooltip();
        }
    }
}

void App::drawWidthTab() {
    const uint32_t endFrame = analysisEnd(*cur_);
    const uint32_t maxWidth = 20;

    std::vector<std::vector<uint32_t>> hists;
    for (const KeyRow& row : cur_->rows) hists.push_back(widthHistogram(row.runs, endFrame, maxWidth));
    std::vector<uint32_t> dirTotal(maxWidth + 1, 0);
    for (size_t r = 0; r < cur_->rows.size(); ++r) {
        if (!cur_->rows[r].def.isDirection) continue;
        for (uint32_t w = 0; w <= maxWidth; ++w) dirTotal[w] += hists[r][w];
    }
    uint32_t dirSum = 0;
    for (uint32_t w = 1; w <= maxWidth; ++w) dirSum += dirTotal[w];

    ImGui::TextDisabled("%s", tr("押している長さ(フレーム)ごとの回数。20は「20以上」。割合は方向キー合計での値",
                                 "Count by press width in frames. 20 = 20 or more. % is of the direction-key total"));
    const int cols = static_cast<int>(cur_->rows.size()) + 3;
    if (ImGui::BeginTable("widthTable", cols,
                          ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
                          ImGuiTableFlags_SizingFixedFit)) {
        ImGui::TableSetupScrollFreeze(1, 1);
        ImGui::TableSetupColumn(tr("長さ(f)", "Width(f)"));
        for (const KeyRow& row : cur_->rows) ImGui::TableSetupColumn(row.def.name);
        ImGui::TableSetupColumn(tr("方向合計", "Dir total"));
        ImGui::TableSetupColumn(tr("割合", "%"));
        ImGui::TableHeadersRow();
        for (uint32_t w = 1; w <= maxWidth; ++w) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Text(w == maxWidth ? "%u+" : "%u", w);
            for (size_t r = 0; r < cur_->rows.size(); ++r) {
                ImGui::TableNextColumn();
                ImGui::Text("%u", hists[r][w]);
            }
            ImGui::TableNextColumn();
            ImGui::Text("%u", dirTotal[w]);
            ImGui::TableNextColumn();
            ImGui::Text("%.1f%%", dirSum ? 100.0 * dirTotal[w] / dirSum : 0.0);
        }
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::Text("%s", tr("合計", "Total"));
        for (size_t r = 0; r < cur_->rows.size(); ++r) {
            uint32_t sum = 0;
            for (uint32_t w = 1; w <= maxWidth; ++w) sum += hists[r][w];
            ImGui::TableNextColumn();
            ImGui::Text("%u", sum);
        }
        ImGui::TableNextColumn();
        ImGui::Text("%u", dirSum);
        ImGui::TableNextColumn();
        ImGui::EndTable();
    }
}

void App::drawWindowTab() {
    ImGui::SetNextItemWidth(220);
    ImGui::SliderInt(tr("窓の長さ(フレーム)", "Window (frames)"), &cur_->windowFrames, 5, 180);
    ImGui::SameLine();
    std::vector<std::string> seriesLabels;
    for (const KeyRow& row : cur_->rows) if (row.def.isDirection) seriesLabels.push_back(row.def.name);
    seriesLabels.push_back(tr("方向キー全部", "All dir keys"));
    std::vector<const char*> seriesNames;
    for (const std::string& s : seriesLabels) seriesNames.push_back(s.c_str());
    if (cur_->windowSeries >= static_cast<int>(seriesNames.size())) cur_->windowSeries =
        static_cast<int>(seriesNames.size()) - 1;
    ImGui::SetNextItemWidth(160);
    ImGui::Combo(tr("対象", "Series"), &cur_->windowSeries, seriesNames.data(),
                 static_cast<int>(seriesNames.size()));

    const uint32_t endFrame = analysisEnd(*cur_);
    std::vector<const std::vector<Run>*> lists;
    if (cur_->windowSeries == static_cast<int>(seriesLabels.size()) - 1) {
        for (const KeyRow& row : cur_->rows) if (row.def.isDirection) lists.push_back(&row.runs);
    }
    else {
        int idx = 0;
        for (const KeyRow& row : cur_->rows) {
            if (!row.def.isDirection) continue;
            if (idx++ == cur_->windowSeries) lists.push_back(&row.runs);
        }
    }
    const std::vector<uint32_t> starts = collectStarts(lists, endFrame);
    const uint32_t shown = std::min<uint32_t>(endFrame, static_cast<uint32_t>(cur_->data.frames.size()));
    const std::vector<uint16_t> counts = windowPressCounts(starts, shown, static_cast<uint32_t>(cur_->windowFrames));

    std::vector<float> xs(shown), ys(shown);
    uint16_t best = 0;
    uint32_t bestFrame = 0;
    for (uint32_t f = 0; f < shown; ++f) {
        xs[f] = static_cast<float>(f);
        ys[f] = counts[f];
        if (counts[f] > best) {
            best = counts[f];
            bestFrame = f;
        }
    }
    ImGui::Text("%s", fmt(tr("最大: %u 回(窓の開始フレーム %u、窓 %d フレーム)",
                             "Max: %u presses (window starts at frame %u, %d frames)"),
                          static_cast<unsigned>(best), bestFrame, cur_->windowFrames).c_str());
    const float plotW = std::max(ImGui::GetContentRegionAvail().x, 200.0f);
    float visibleSpan = plotW / cur_->pxPerFrame;
    const float maxScroll = std::max(1.0f, static_cast<float>(shown) - visibleSpan);
    cur_->scrollFrame = std::clamp(cur_->scrollFrame, 0.0f, maxScroll);
    ImGui::SetNextItemWidth(-1);
    ImGui::SliderFloat("##windowScrollSlider", &cur_->scrollFrame, 0.0f, maxScroll,
                       tr("表示の開始フレーム %.0f", "view starts at frame %.0f"));
    const ImVec2 plotMin = ImGui::GetCursorScreenPos();
    const ImVec2 plotSize = ImGui::GetContentRegionAvail();
    applyPlotWheelZoom(cur_->scrollFrame, cur_->pxPerFrame, plotW, static_cast<float>(shown), visibleSpan, plotMin,
                       plotSize);
    if (ImPlot::BeginPlot("##windowPlot", ImVec2(-1, -1), ImPlotFlags_NoMenus | ImPlotFlags_NoMouseText)) {
        ImPlot::SetupAxes(tr("窓の開始フレーム", "Window start frame"), tr("押し回数", "Presses"));
        ImPlot::SetupAxisLimits(ImAxis_Y1, 0, std::max<double>(5, best + 1), ImPlotCond_Always);
        ImPlot::SetupAxisLimits(ImAxis_X1, cur_->scrollFrame, cur_->scrollFrame + visibleSpan, ImPlotCond_Always);
        if (shown > 0) ImPlot::PlotLine("presses", xs.data(), ys.data(), static_cast<int>(shown));
        if (shown > 0 && ImPlot::IsPlotHovered()) {
            const double mouseFrame = ImPlot::GetPlotMousePos().x;
            if (mouseFrame >= 0.0 && mouseFrame < shown) {
                const uint32_t frame = static_cast<uint32_t>(std::lround(mouseFrame));
                if (frame < shown) {
                    ImGui::BeginTooltip();
                    ImGui::Text("%s", fmt(tr("フレーム %u: %u 回", "Frame %u: %u presses"), frame,
                                          static_cast<unsigned>(counts[frame])).c_str());
                    ImGui::EndTooltip();
                }
            }
        }
        ImPlot::EndPlot();
    }
}

void App::drawFpsTab() {
    if (cur_->data.fpsSamples.empty()) {
        ImGui::TextUnformatted(tr("この形式には記録FPSがありません。", "No FPS samples in this file."));
        return;
    }
    const size_t n = cur_->data.fpsSamples.size();
    std::vector<float> xs(n), ys(n);
    for (size_t i = 0; i < n; ++i) {
        xs[i] = static_cast<float>(i * 30);
        ys[i] = cur_->data.fpsSamples[i];
    }
    ImGui::TextDisabled("%s", tr("30フレームごとにゲームが記録した値(横軸はフレーム)。オレンジの線は60",
                                 "Value recorded by the game every 30 frames. Orange line = 60"));
    const float plotW = std::max(ImGui::GetContentRegionAvail().x, 200.0f);
    float visibleSpan = plotW / cur_->pxPerFrame;
    const float frameCount = static_cast<float>(cur_->data.frames.size());
    const float maxScroll = std::max(1.0f, frameCount - visibleSpan);
    cur_->scrollFrame = std::clamp(cur_->scrollFrame, 0.0f, maxScroll);
    ImGui::SetNextItemWidth(-1);
    ImGui::SliderFloat("##fpsScrollSlider", &cur_->scrollFrame, 0.0f, maxScroll,
                       tr("表示の開始フレーム %.0f", "view starts at frame %.0f"));
    const ImVec2 plotMin = ImGui::GetCursorScreenPos();
    const ImVec2 plotSize = ImGui::GetContentRegionAvail();
    applyPlotWheelZoom(cur_->scrollFrame, cur_->pxPerFrame, plotW, frameCount, visibleSpan, plotMin, plotSize);
    if (ImPlot::BeginPlot("##fpsPlot", ImVec2(-1, -1), ImPlotFlags_NoMenus | ImPlotFlags_NoMouseText)) {
        ImPlot::SetupAxes(tr("フレーム", "Frame"), "FPS");
        ImPlot::SetupAxisLimits(ImAxis_X1, cur_->scrollFrame, cur_->scrollFrame + visibleSpan, ImPlotCond_Always);
        const double lo = *std::min_element(ys.begin(), ys.end());
        const double hi = *std::max_element(ys.begin(), ys.end());
        ImPlot::SetupAxisLimits(ImAxis_Y1, std::min(lo, 60.0) - 5, std::max(hi, 60.0) + 5, ImPlotCond_Always);
        ImPlot::PlotLine("fps", xs.data(), ys.data(), static_cast<int>(n));
        const double sixty = 60.0;
        ImPlot::PlotInfLines("60", &sixty, 1, ImPlotInfLinesFlags_Horizontal);
        if (ImPlot::IsPlotHovered()) {
            const double mouseFrame = ImPlot::GetPlotMousePos().x;
            const long sample = std::lround(mouseFrame / 30.0);
            if (mouseFrame >= 0.0 && sample >= 0 && sample < static_cast<long>(n)) {
                const size_t index = static_cast<size_t>(sample);
                ImGui::BeginTooltip();
                ImGui::Text("%s", fmt(tr("フレーム %u: %u FPS", "Frame %u: %u FPS"),
                                      static_cast<unsigned>(index * 30),
                                      static_cast<unsigned>(cur_->data.fpsSamples[index])).c_str());
                ImGui::EndTooltip();
            }
        }
        ImPlot::EndPlot();
    }
}

void App::drawRawTab() {
    ImGui::TextDisabled("%s", tr("フレームごとの生データ(CSVには「ファイル」メニューから書き出せます)", "Raw per-frame data (export via File menu)"));
    const int cols = 4 + static_cast<int>(cur_->rows.size()) + 2;
    if (!ImGui::BeginTable("rawTable", cols,
                           ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY |
                           ImGuiTableFlags_ScrollX | ImGuiTableFlags_SizingFixedFit)) return;
    ImGui::TableSetupScrollFreeze(1, 1);
    for (const char* h : {"Frame", "Held", "Pressed", "Released"}) ImGui::TableSetupColumn(h);
    for (const KeyRow& row : cur_->rows) ImGui::TableSetupColumn(row.def.name);
    ImGui::TableSetupColumn("FPS");
    ImGui::TableSetupColumn("Time(s)");
    ImGui::TableHeadersRow();
    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(cur_->data.frames.size()));
    while (clipper.Step()) {
        for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
            const FrameInput& f = cur_->data.frames[static_cast<size_t>(i)];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::Text("%d", i);
            ImGui::TableNextColumn();
            ImGui::Text("%04X", f.held);
            ImGui::TableNextColumn();
            ImGui::Text("%04X", f.pressed);
            ImGui::TableNextColumn();
            ImGui::Text("%04X", f.released);
            for (const KeyRow& row : cur_->rows) {
                ImGui::TableNextColumn();
                ImGui::Text("%d", (f.held & row.def.mask) ? 1 : 0);
            }
            const size_t chunk = static_cast<size_t>(i) / 30;
            ImGui::TableNextColumn();
            if (cur_->data.fpsSamples.empty()) ImGui::TextUnformatted("-");
            else ImGui::Text("%d", chunk < cur_->data.fpsSamples.size() ? cur_->data.fpsSamples[chunk] : 0);
            ImGui::TableNextColumn();
            ImGui::Text("%.4f", cur_->realTime[static_cast<size_t>(i)]);
        }
    }
    ImGui::EndTable();
}
