cmake_minimum_required(VERSION 3.20)
project(Viz-Notch LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(Viz-Notch WIN32
    src/main.cpp
    src/renderer.cpp
    src/renderer.hpp
    src/fullscreen.cpp
    src/fullscreen.hpp
    src/tray.cpp
    src/tray.hpp
    src/media.cpp
    src/media.hpp
    src/volume.cpp
    src/volume.hpp
    src/battery.cpp
    src/battery.hpp
    src/audio_status.cpp
    src/audio_status.hpp
    src/weather.cpp
    src/weather.hpp
    src/app_mixer.cpp
    src/app_mixer.hpp
    src/chikoo.cpp
    src/chikoo.hpp
    src/spring.hpp
    src/monitors.hpp
    src/monitors.cpp
    src/settings_window.hpp
    src/settings_window.cpp
    src/settings.hpp
    src/settings.cpp
    src/taskbar.hpp
    src/taskbar.cpp
    src/beat_glow.hpp
    src/beat_glow.cpp
    src/beat_detector.hpp
    src/beat_detector.cpp
    src/bluetooth_monitor.cpp
    src/bluetooth_monitor.hpp
)

target_compile_definitions(Viz-Notch PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

target_link_libraries(Viz-Notch PRIVATE
    d3d11
    dxgi
    d2d1
    dwrite
    dcomp
    dwmapi
    windowscodecs
    windowsapp
    winhttp
    ole32
    shell32
    user32
    gdi32
    advapi32
    setupapi
    bthprops
)