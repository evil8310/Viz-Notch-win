#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "settings.hpp"
#include <shlobj.h>
#include <algorithm>
#include <cmath>
#include <string>

namespace {
    std::wstring getSettingsFilePath() {
        wchar_t appData[MAX_PATH] = {};
        if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, appData))) {
            std::wstring dir = std::wstring(appData) + L"\\Viz-Notch";
            CreateDirectoryW(dir.c_str(), nullptr);
            return dir + L"\\settings.ini";
        }
        return L".\\settings.ini";
    }

    bool readBool(const wchar_t* sec, const wchar_t* key, bool defVal, const std::wstring& path) {
        return GetPrivateProfileIntW(sec, key, defVal ? 1 : 0, path.c_str()) != 0;
    }

    int readInt(const wchar_t* sec, const wchar_t* key, int defVal, const std::wstring& path) {
        return static_cast<int>(GetPrivateProfileIntW(sec, key, defVal, path.c_str()));
    }

    void writeInt(const wchar_t* sec, const wchar_t* key, int val, const std::wstring& path) {
        std::wstring str = std::to_wstring(val);
        WritePrivateProfileStringW(sec, key, str.c_str(), path.c_str());
    }
}

namespace SettingsStore {
    AppSettings load() {
        AppSettings s;
        std::wstring path = getSettingsFilePath();

        s.startWithWindows     = readBool(L"General", L"StartWithWindows",   s.startWithWindows, path);
        s.autoHideFullscreen   = readBool(L"General", L"AutoHideFullscreen", s.autoHideFullscreen, path);
        s.slimOnMaximized      = readBool(L"General", L"SlimOnMaximized",    s.slimOnMaximized, path);
        s.monitorIndex         = std::max(0, readInt(L"General", L"MonitorIndex", s.monitorIndex, path));
        s.defaultIdleTab       = std::clamp(readInt(L"General", L"DefaultIdleTab", s.defaultIdleTab, path), 0, 3);
        s.scrollVolume         = readBool(L"General", L"ScrollVolume",       s.scrollVolume, path);
        s.swipeTabs            = readBool(L"General", L"SwipeTabs",          s.swipeTabs, path);

        s.enableWeather        = readBool(L"Modules", L"EnableWeather",      s.enableWeather, path);
        s.showIdleWeather      = readBool(L"Modules", L"ShowIdleWeather",    s.showIdleWeather, path);
        s.useFahrenheit        = readBool(L"Modules", L"UseFahrenheit",      s.useFahrenheit, path);
        s.enableMixer          = readBool(L"Modules", L"EnableMixer",        s.enableMixer, path);
        s.enableChikoo         = readBool(L"Modules", L"EnableChikoo",       s.enableChikoo, path);
        s.showChikooBubble     = readBool(L"Modules", L"ShowChikooBubble",   s.showChikooBubble, path);

        s.taskbarMode          = std::clamp(readInt(L"Appearance", L"TaskbarMode", s.taskbarMode, path), 0, 3);

        s.beatGlowMode         = std::clamp(readInt(L"BeatGlow", L"Style", s.beatGlowMode, path), 0, 5);
        s.beatGlowReactivity   = std::clamp(readInt(L"BeatGlow", L"Reactivity", s.beatGlowReactivity, path), 0, 3);
        s.beatGlowThickness    = static_cast<float>(std::clamp(readInt(L"BeatGlow", L"ThicknessPx", 10, path), 2, 28));
        s.beatGlowOpacity      = static_cast<float>(std::clamp(readInt(L"BeatGlow", L"OpacityPct", 85, path), 15, 100)) / 100.0f;
        s.beatGlowOutlineNotch = readBool(L"BeatGlow", L"OutlineNotch", s.beatGlowOutlineNotch, path);
        s.beatGlowColorTheme   = std::clamp(readInt(L"BeatGlow", L"ColorTheme", s.beatGlowColorTheme, path), 0, 4);

        s.enableVolumeHud      = readBool(L"HUDs", L"EnableVolumeHud",       s.enableVolumeHud, path);
        s.enableBatteryHud     = readBool(L"HUDs", L"EnableBatteryHud",      s.enableBatteryHud, path);
        s.enableDeviceHud      = readBool(L"HUDs", L"EnableDeviceHud",       s.enableDeviceHud, path);
        s.enableMicIndicator   = readBool(L"HUDs", L"EnableMicIndicator",    s.enableMicIndicator, path);
        s.enableCamIndicator   = readBool(L"HUDs", L"EnableCamIndicator",    s.enableCamIndicator, path);

        return s;
    }

    void save(const AppSettings& s) {
        std::wstring path = getSettingsFilePath();

        writeInt(L"General", L"StartWithWindows",   s.startWithWindows ? 1 : 0, path);
        writeInt(L"General", L"AutoHideFullscreen", s.autoHideFullscreen ? 1 : 0, path);
        writeInt(L"General", L"SlimOnMaximized",    s.slimOnMaximized ? 1 : 0, path);
        writeInt(L"General", L"MonitorIndex",       s.monitorIndex, path);
        writeInt(L"General", L"DefaultIdleTab",     s.defaultIdleTab, path);
        writeInt(L"General", L"ScrollVolume",       s.scrollVolume ? 1 : 0, path);
        writeInt(L"General", L"SwipeTabs",          s.swipeTabs ? 1 : 0, path);

        writeInt(L"Modules", L"EnableWeather",      s.enableWeather ? 1 : 0, path);
        writeInt(L"Modules", L"ShowIdleWeather",    s.showIdleWeather ? 1 : 0, path);
        writeInt(L"Modules", L"UseFahrenheit",      s.useFahrenheit ? 1 : 0, path);
        writeInt(L"Modules", L"EnableMixer",        s.enableMixer ? 1 : 0, path);
        writeInt(L"Modules", L"EnableChikoo",       s.enableChikoo ? 1 : 0, path);
        writeInt(L"Modules", L"ShowChikooBubble",   s.showChikooBubble ? 1 : 0, path);

        writeInt(L"Appearance", L"TaskbarMode",     s.taskbarMode, path);

        writeInt(L"BeatGlow", L"Style",             s.beatGlowMode, path);
        writeInt(L"BeatGlow", L"Reactivity",        s.beatGlowReactivity, path);
        writeInt(L"BeatGlow", L"ThicknessPx",       static_cast<int>(std::round(s.beatGlowThickness)), path);
        writeInt(L"BeatGlow", L"OpacityPct",        static_cast<int>(std::round(s.beatGlowOpacity * 100.0f)), path);
        writeInt(L"BeatGlow", L"OutlineNotch",      s.beatGlowOutlineNotch ? 1 : 0, path);
        writeInt(L"BeatGlow", L"ColorTheme",        s.beatGlowColorTheme, path);

        writeInt(L"HUDs", L"EnableVolumeHud",       s.enableVolumeHud ? 1 : 0, path);
        writeInt(L"HUDs", L"EnableBatteryHud",      s.enableBatteryHud ? 1 : 0, path);
        writeInt(L"HUDs", L"EnableDeviceHud",       s.enableDeviceHud ? 1 : 0, path);
        writeInt(L"HUDs", L"EnableMicIndicator",    s.enableMicIndicator ? 1 : 0, path);
        writeInt(L"HUDs", L"EnableCamIndicator",    s.enableCamIndicator ? 1 : 0, path);
    }

    void applyStartWithWindows(bool enable) {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
            0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS) {
            return;
        }

        if (enable) {
            wchar_t exePath[MAX_PATH] = {};
            if (GetModuleFileNameW(nullptr, exePath, ARRAYSIZE(exePath)) > 0) {
                std::wstring quoted = std::wstring(L"\"") + exePath + L"\"";
                RegSetValueExW(hKey, L"WinNotch", 0, REG_SZ,
                    reinterpret_cast<const BYTE*>(quoted.c_str()),
                    static_cast<DWORD>((quoted.size() + 1) * sizeof(wchar_t)));
            }
        } else {
            RegDeleteValueW(hKey, L"Viz-Notch");
        }
        RegCloseKey(hKey);
    }
}