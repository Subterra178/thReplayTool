#pragma once
#include <SDL3/SDL.h>
#include "imgui.h"
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>
#include "analysis/analysis.h"
#include "core/keyDefs.h"
#include "core/replayMeta.h"
#include "core/replayData.h"

class NativeMenu;

class App {
public:
    explicit App(SDL_Window* window);
    ~App();

    void setJapanese(bool value) { japanese_ = value; }
    void setInitialTab(const std::string& name) { initialTab_ = name; }
    void setInitialView(float startFrame, float pxPerFrame);
    void setInitialStage(int index) { initialStage_ = index; }

    void postOpenPath(const std::string& path);
    void postExportPath(const std::string& path);
    void postExportXlsxPath(const std::string& path);

    bool loadFile(const std::string& path);
    void drawFrame();
    void shutdown();

private:
    struct KeyRow {
        KeyDef def;
        std::vector<Run> runs;
    };

    struct Doc {
        int id = 0;
        bool open = true;
        std::string path;
        std::string name;
        std::vector<ReplayData> stages;
        int stageIndex = 0;
        ReplayData data;
        ReplayMeta meta;
        std::vector<KeyRow> rows;
        std::vector<double> realTime;

        int manualEnd = 0;
        bool useManualEnd = false;

        float pxPerFrame = 1.0f;
        float scrollFrame = 0.0f;
        bool needFit = true;

        int windowFrames = 30;
        int windowSeries = 4;
    };

    using StatRow = std::pair<std::string, std::string>;

    void selectStage(Doc& doc, int index);
    void processPending();
    void showOpenDialog();
    void showExportDialog();
    void showExportXlsxDialog();

    void drawMenuBar();
    void drawToolbar();
    void initializeNativeMenu();
    void drawDocument();
    void drawCompareTab();
    void drawInfoTab();
    void drawTimelineTab();
    void drawWidthTab();
    void drawWindowTab();
    void drawFpsTab();
    void drawRawTab();
    void drawRangeControls();

    std::vector<StatRow> buildMetaRows(const Doc& doc) const;
    std::vector<StatRow> buildStats(const Doc& doc) const;
    const char* tr(const char* jp, const char* en) const { return japanese_ ? jp : en; }
    ImGuiTabItemFlags tabFlags(const char* id) const;
    uint32_t analysisEnd(const Doc& doc) const;

    SDL_Window* window_ = nullptr;
    bool japanese_ = false;

    std::mutex pendingMutex_;
    std::string pendingOpen_;
    std::string pendingExport_;
    std::string pendingExportXlsx_;

    std::vector<std::unique_ptr<Doc>> docs_;
    Doc* cur_ = nullptr;
    Doc* activeDoc_ = nullptr;
    int nextDocId_ = 1;
    int selectDocId_ = -1;
    std::string loadError_;

    int initialStage_ = 0;
    bool hasInitialView_ = false;
    float initialViewStart_ = 0.0f;
    float initialViewPx_ = 1.0f;

    std::string initialTab_;
    int frameCounter_ = 0;
    std::unique_ptr<NativeMenu> nativeMenu_;
};
