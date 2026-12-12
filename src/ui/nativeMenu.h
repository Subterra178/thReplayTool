#pragma once
#include <SDL3/SDL.h>

#include <functional>
#include <memory>

class NativeMenu {
public:
    enum class Command {
        Open,
        CloseTab,
        ExportCsv,
        ExportXlsx,
    };

    using Handler = std::function<void(Command)>;

    NativeMenu(SDL_Window* window, bool japanese, Handler handler);
    ~NativeMenu();

    bool isActive() const;
    void update(bool hasDocument);
    void processEvents();
    void shutdown();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};