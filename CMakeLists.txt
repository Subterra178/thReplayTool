cmake_minimum_required(VERSION 3.16)
project(thReplayTool LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)

# --- 外部ライブラリ(初回の configure で自動取得) ---
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
FetchContent_Declare(SDL3 GIT_REPOSITORY https://github.com/libsdl-org/SDL.git GIT_TAG release-3.2.28 GIT_SHALLOW TRUE)
FetchContent_Declare(imgui GIT_REPOSITORY https://github.com/ocornut/imgui.git GIT_TAG v1.91.9b GIT_SHALLOW TRUE)
FetchContent_Declare(implot GIT_REPOSITORY https://github.com/epezent/implot.git GIT_TAG v0.17 GIT_SHALLOW TRUE)
# minizはソースだけ取得して自前でビルドする(同梱のCMakeLists.txtが古いCMake前提のため)
FetchContent_Declare(miniz GIT_REPOSITORY https://github.com/richgel999/miniz.git GIT_TAG 3.0.2 GIT_SHALLOW TRUE SOURCE_SUBDIR thNoSuchDir)
FetchContent_MakeAvailable(SDL3 imgui implot miniz)

if(TARGET SDL3::SDL3)
    set(thSdlTarget SDL3::SDL3)
else()
    set(thSdlTarget SDL3::SDL3-static)
endif()

set(thHasLinuxDbusMenu OFF)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(DBUSMENU QUIET IMPORTED_TARGET dbusmenu-glib-0.4)
        pkg_check_modules(GIO QUIET IMPORTED_TARGET gio-2.0)
        pkg_check_modules(X11 QUIET IMPORTED_TARGET x11)
        if(DBUSMENU_FOUND AND GIO_FOUND AND X11_FOUND)
            set(thHasLinuxDbusMenu ON)
        endif()
    endif()
endif()

add_library(minizLib STATIC
    ${miniz_SOURCE_DIR}/miniz.c
    ${miniz_SOURCE_DIR}/miniz_tdef.c
    ${miniz_SOURCE_DIR}/miniz_tinfl.c
    ${miniz_SOURCE_DIR}/miniz_zip.c
)
target_include_directories(minizLib PUBLIC ${miniz_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/third_party/minizExport)

add_library(imguiLib STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdlrenderer3.cpp
    ${implot_SOURCE_DIR}/implot.cpp
    ${implot_SOURCE_DIR}/implot_items.cpp
)
target_include_directories(imguiLib PUBLIC ${imgui_SOURCE_DIR} ${implot_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_definitions(imguiLib PUBLIC IMGUI_USER_CONFIG="ui/imguiConfig.h")
target_link_libraries(imguiLib PUBLIC ${thSdlTarget})

# --- 解析コア(GUIに依存しない) ---
add_library(thCore STATIC
    src/core/decode.cpp
    src/core/replayParser.cpp
    src/core/th06Parser.cpp
    src/core/th06ncParser.cpp
    src/core/th07Parser.cpp
    src/core/th08Parser.cpp
    src/core/th09Parser.cpp
    src/core/th095Parser.cpp
    src/core/th10Parser.cpp
    src/core/th11Parser.cpp
    src/core/th12Parser.cpp
    src/core/th125Parser.cpp
    src/core/th128Parser.cpp
    src/core/th13Parser.cpp
    src/core/th14Parser.cpp
    src/core/th143Parser.cpp
    src/core/th15Parser.cpp
    src/core/th16Parser.cpp
    src/core/th165Parser.cpp
    src/core/th17Parser.cpp
    src/core/th18Parser.cpp
    src/core/th20Parser.cpp
    src/core/csvExport.cpp
    src/core/xlsxExport.cpp
    src/core/sjis.cpp
    src/core/replayMeta.cpp
    src/analysis/analysis.cpp
)
target_include_directories(thCore PUBLIC src)
target_link_libraries(thCore PRIVATE minizLib)

# --- GUI本体 ---
add_executable(thReplayViewer main.cpp src/ui/app.cpp src/ui/nativeMenu.cpp src/ui/theme.cpp)
target_link_libraries(thReplayViewer PRIVATE thCore imguiLib)
if(WIN32)
    set_target_properties(thReplayViewer PROPERTIES WIN32_EXECUTABLE TRUE)
endif()
if(thHasLinuxDbusMenu)
    target_link_libraries(thReplayViewer PRIVATE PkgConfig::DBUSMENU PkgConfig::GIO PkgConfig::X11)
    target_compile_definitions(thReplayViewer PRIVATE TH_HAS_LINUX_DBUSMENU)
endif()

# --- コマンドライン版 ---
add_executable(thReplayTool src/cli/cliMain.cpp)
target_link_libraries(thReplayTool PRIVATE thCore)

if(MINGW)
    target_link_options(thReplayViewer PRIVATE -static)
    target_link_options(thReplayTool PRIVATE -static)
endif()

if(MSVC)
    target_compile_options(thCore PRIVATE /W4 /utf-8)
    target_compile_options(thReplayViewer PRIVATE /W4 /utf-8)
    target_compile_options(thReplayTool PRIVATE /W4 /utf-8)
else()
    target_compile_options(thCore PRIVATE -Wall -Wextra)
    target_compile_options(thReplayViewer PRIVATE -Wall -Wextra)
    target_compile_options(thReplayTool PRIVATE -Wall -Wextra)
endif()
