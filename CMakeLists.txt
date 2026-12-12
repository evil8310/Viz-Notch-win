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
    src/desktop_layer.hpp
    src/desktop_layer.cpp
    src/clock_faces.hpp
    src/clock_faces.cpp
    src/ambient_lock.hpp
    src/ambient_lock.cpp
    src/lyrics_service.hpp
    src/lyrics_service.cpp
    src/live_lyrics.hpp
    src/live_lyrics.cpp
    src/system_telemetry.hpp
    src/system_telemetry.cpp
    src/pomodoro.hpp
    src/pomodoro.cpp
    src/clipboard_history.hpp
    src/clipboard_history.cpp
    src/calendar_service.hpp
    src/calendar_service.cpp
    src/google_calendar_auth.hpp
    src/google_calendar_auth.cpp
    src/updater.cpp
    src/updater.hpp
    src/app.rc
)

target_compile_definitions(Viz-Notch PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

target_link_libraries(Viz-Notch PRIVATE
    d3d11
    d3dcompiler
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
    pdh
    ws2_32
    crypt32
    bcrypt
    winhttp
    urlmon
)