#pragma once
#include <windows.h>

constexpr UINT WM_SETTINGS_CHANGED = WM_APP + 6;
constexpr UINT WM_CHIKOO_RESET_REQ = WM_APP + 7;

struct AppSettings {
    // General & Two Screens
    bool startWithWindows = false;
    bool autoHideFullscreen = true;
    bool slimOnMaximized = true;
    int monitorIndex = 0;         // 0 = Primary / first display
    int defaultIdleTab = 1;       // 0 = Media, 1 = Weather, 2 = Mixer, 3 = Chikoo
    bool scrollVolume = true;
    bool swipeTabs = true;

    // Modules
    bool enableWeather = true;
    bool showIdleWeather = true;
    bool useFahrenheit = false;
    bool enableMixer = true;
    bool enableChikoo = true;
    bool showChikooBubble = true;
    int taskbarMode = 0;          // 0 = Off, 1 = Clear, 2 = Blur, 3 = Album Tint

    // System HUDs & Privacy
    bool enableVolumeHud = true;
    bool enableBatteryHud = true;
    bool enableDeviceHud = true;
    bool enableMicIndicator = true;
    bool enableCamIndicator = true;
};

namespace SettingsStore {
    AppSettings load();
    void save(const AppSettings& s);
    void applyStartWithWindows(bool enable);
}