#include <SDL3/SDL.h>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_sdlrenderer3.h"
#include "imgui.h"
#include "implot.h"
#include "ui/app.h"
#include "ui/theme.h"

namespace {
    bool fileExists(const std::string& path) {
        std::ifstream f(path, std::ios::binary);
        return static_cast<bool>(f);
    }

    bool loadJapaneseFont(ImGuiIO& io, const std::string& userPath, float size) {
        std::vector<std::string> candidates;
        if (!userPath.empty()) candidates.push_back(userPath);
        const char* defaults[] = {
            "C:/Windows/Fonts/YuGothM.ttc", "C:/Windows/Fonts/meiryo.ttc", "C:/Windows/Fonts/msgothic.ttc",
            "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
            "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
            "/usr/share/fonts/google-noto-cjk/NotoSansCJK-Regular.ttc",
            "/usr/share/fonts/truetype/noto/NotoSansCJK-Regular.ttc",
            "/usr/share/fonts/opentype/ipafont-gothic/ipag.ttf",
            "/usr/share/fonts/truetype/fonts-japanese-gothic.ttf",
            "/System/Library/Fonts/ヒラギノ角ゴシック W3.ttc",
        };
        for (const char* p : defaults) candidates.push_back(p);
        for (const std::string& p : candidates) {
            if (!fileExists(p)) continue;
            if (io.Fonts->AddFontFromFileTTF(p.c_str(), size, nullptr, io.Fonts->GetGlyphRangesJapanese())) return true;
        }
        return false;
    }
}

int main(int argc, char** argv) {
    std::vector<std::string> replayPaths;
    std::string screenshotPath;
    std::string fontPath;
    std::string tab;
    int stageArg = 1;
    float viewStart = -1.0f;
    float viewPx = 0.0f;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "--screenshot" && i + 1 < argc) screenshotPath = argv[++i];
        else if (a == "--font" && i + 1 < argc) fontPath = argv[++i];
        else if (a == "--tab" && i + 1 < argc) tab = argv[++i];
        else if (a == "--stage" && i + 1 < argc) stageArg = std::atoi(argv[++i]);
        else if (a == "--view" && i + 2 < argc) {
            viewStart = static_cast<float>(std::atof(argv[++i]));
            viewPx = static_cast<float>(std::atof(argv[++i]));
        }
        else if (a[0] != '-') replayPaths.push_back(a);
    }

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    if (!SDL_CreateWindowAndRenderer("thReplayViewer", 1100, 680, SDL_WINDOW_RESIZABLE, &window, &renderer)) {
        std::fprintf(stderr, "window creation failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_SetRenderVSync(renderer, 1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImPlot::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    style();
    ImPlot::StyleColorsLight();
    const bool japanese = loadJapaneseFont(io, fontPath, 18.0f);
    ImGui_ImplSDL3_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer3_Init(renderer);

    App app(window);
    app.setJapanese(japanese);
    app.setInitialTab(tab);
    app.setInitialStage(stageArg - 1);
    if (viewStart >= 0.0f) app.setInitialView(viewStart, viewPx);
    for (const std::string& p : replayPaths) app.loadFile(p);

    bool running = true;
    int frameNo = 0;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            ImGui_ImplSDL3_ProcessEvent(&event);
            if (event.type == SDL_EVENT_QUIT) running = false;
            if (event.type == SDL_EVENT_DROP_FILE && event.drop.data) app.postOpenPath(event.drop.data);
        }
        ImGui_ImplSDLRenderer3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        app.drawFrame();
        ImGui::Render();
        SDL_SetRenderDrawColor(renderer, 240, 240, 240, 255);
        SDL_RenderClear(renderer);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);

        ++frameNo;
        if (!screenshotPath.empty() && frameNo == 8) {
            SDL_Surface* surface = SDL_RenderReadPixels(renderer, nullptr);
            if (surface) {
                SDL_SaveBMP(surface, screenshotPath.c_str());
                SDL_DestroySurface(surface);
            }
            else {
                std::fprintf(stderr, "screenshot failed: %s\n", SDL_GetError());
            }
            running = false;
        }
        SDL_RenderPresent(renderer);
    }

    app.shutdown();
    ImGui_ImplSDLRenderer3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}
