cmake_minimum_required(VERSION 3.20)
project(RiftC VERSION 1.2.7 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_executable(RiftLauncher WIN32
    src/main.cpp

    src/core/memory.cpp
    src/core/instances.cpp
    src/core/offsets.cpp
    src/core/game.cpp
    src/core/input.cpp
    src/core/config.cpp
    src/core/discord_webhook.cpp
    src/core/island.cpp
    src/core/obstacle_map.cpp
    src/core/boat_model.cpp
    src/core/navigator.cpp
    src/core/farm_bot.cpp
    src/core/sound.cpp
    src/core/process.cpp

    src/ui/imgui.cpp
    src/ui/imgui_draw.cpp
    src/ui/imgui_tables.cpp
    src/ui/imgui_widgets.cpp
    src/ui/backends/imgui_impl_dx11.cpp
    src/ui/backends/imgui_impl_win32.cpp
    src/ui/glass/glass.cpp
    src/ui/glass/backdrop.cpp
    src/ui/glass/surfaces.cpp
)

target_include_directories(RiftLauncher PRIVATE
    src
    src/core
    src/ui
    src/ui/glass
    src/ui/app
    src/ui/data
    src/ui/backends
)

target_compile_definitions(RiftLauncher PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    _CRT_SECURE_NO_WARNINGS
    APP_VERSION="${PROJECT_VERSION}"
)

target_compile_options(RiftLauncher PRIVATE
    /utf-8
    /W3
    /MP
    $<$<CONFIG:Release>:/O2>
)

target_link_libraries(RiftLauncher PRIVATE
    d3d11
    dxgi
    d3dcompiler
    dwmapi
    user32
    gdi32
    advapi32
    shell32
    ole32
    winmm
    urlmon
    wininet
    windowscodecs
)

set_target_properties(RiftLauncher PROPERTIES
    OUTPUT_NAME "RiftLauncher"
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
)
