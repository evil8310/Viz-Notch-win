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

        s.startWithWindows         = readBool(L"General", L"StartWithWindows",   s.startWithWindows, path);
        s.autoHideFullscreen       = readBool(L"General", L"AutoHideFullscreen", s.autoHideFullscreen, path);
        s.slimOnMaximized          = readBool(L"General", L"SlimOnMaximized",    s.slimOnMaximized, path);
        s.monitorIndex             = std::max(0, readInt(L"General", L"MonitorIndex", s.monitorIndex, path));
        s.defaultIdleTab           = std::clamp(readInt(L"General", L"DefaultIdleTab", s.defaultIdleTab, path), 0, 6);
        s.scrollVolume             = readBool(L"General", L"ScrollVolume",       s.scrollVolume, path);
        s.swipeTabs                = readBool(L"General", L"SwipeTabs",          s.swipeTabs, path);

        s.enableWeather            = readBool(L"Modules", L"EnableWeather",      s.enableWeather, path);
        s.showIdleWeather          = readBool(L"Modules", L"ShowIdleWeather",    s.showIdleWeather, path);
        s.useFahrenheit            = readBool(L"Modules", L"UseFahrenheit",      s.useFahrenheit, path);
        s.enableMixer              = readBool(L"Modules", L"EnableMixer",        s.enableMixer, path);
        s.enableChikoo             = readBool(L"Modules", L"EnableChikoo",       s.enableChikoo, path);
        s.showChikooBubble         = readBool(L"Modules", L"ShowChikooBubble",   s.showChikooBubble, path);
        s.enableClipboardHistory   = readInt(L"Modules", L"EnableClipboardHistory", s.enableClipboardHistory ? 1 : 0, path) != 0;

        s.taskbarMode              = std::clamp(readInt(L"Appearance", L"TaskbarMode", s.taskbarMode, path), 0, 3);

        s.beatGlowMode             = std::clamp(readInt(L"BeatGlow", L"Style", s.beatGlowMode, path), 0, 5);
        s.beatGlowReactivity       = std::clamp(readInt(L"BeatGlow", L"Reactivity", s.beatGlowReactivity, path), 0, 3);
        s.beatGlowThickness        = static_cast<float>(std::clamp(readInt(L"BeatGlow", L"ThicknessPx", 10, path), 2, 28));
        s.beatGlowOpacity          = static_cast<float>(std::clamp(readInt(L"BeatGlow", L"OpacityPct", 85, path), 15, 100)) / 100.0f;
        s.beatGlowOutlineNotch     = readBool(L"BeatGlow", L"OutlineNotch", s.beatGlowOutlineNotch, path);
        s.beatGlowColorTheme       = std::clamp(readInt(L"BeatGlow", L"ColorTheme", s.beatGlowColorTheme, path), 0, 4);

        s.desktopMode              = std::clamp(readInt(L"DesktopLayer", L"Mode", s.desktopMode, path), 0, 6);
        s.desktopColorTheme        = std::clamp(readInt(L"DesktopLayer", L"ColorTheme", s.desktopColorTheme, path), 0, 11);
        s.desktopCardStyle         = std::clamp(readInt(L"DesktopLayer", L"CardStyle", s.desktopCardStyle, path), 0, 2);
        s.desktopPosition          = std::clamp(readInt(L"DesktopLayer", L"Position", s.desktopPosition, path), 0, 4);
        s.desktopScale             = static_cast<float>(std::clamp(readInt(L"DesktopLayer", L"ScalePct", 100, path), 60, 140)) / 100.0f;
        s.desktopOpacity           = static_cast<float>(std::clamp(readInt(L"DesktopLayer", L"OpacityPct", 92, path), 20, 100)) / 100.0f;
        s.desktopAmbientBackdrop   = readBool(L"DesktopLayer", L"AmbientBackdrop", s.desktopAmbientBackdrop, path);
        s.desktopAudioReactive     = readBool(L"DesktopLayer", L"AudioReactive",   s.desktopAudioReactive, path);
        s.desktopParticles         = readBool(L"DesktopLayer", L"Particles",       s.desktopParticles, path);
        s.desktopVinylDetails      = readBool(L"DesktopLayer", L"VinylDetails",    s.desktopVinylDetails, path);
        s.desktopShowTrackInfo     = readBool(L"DesktopLayer", L"ShowTrackInfo",   s.desktopShowTrackInfo, path);
        s.desktopHideWhenIdle      = readBool(L"DesktopLayer", L"HideWhenIdle",    s.desktopHideWhenIdle, path);

        s.clockDesktopEnabled      = readBool(L"ClockLock", L"DesktopClock",     s.clockDesktopEnabled, path);
        s.clockFace                = std::clamp(readInt(L"ClockLock", L"ClockFace", s.clockFace, path), 0, 6);
        s.clock24Hour              = readBool(L"ClockLock", L"Use24Hour",        s.clock24Hour, path);
        s.clockShowSeconds         = readBool(L"ClockLock", L"ShowSeconds",      s.clockShowSeconds, path);
        s.clockShowDate            = readBool(L"ClockLock", L"ShowDate",         s.clockShowDate, path);
        s.clockDesktopPosition     = std::clamp(readInt(L"ClockLock", L"DesktopPosition", s.clockDesktopPosition, path), 0, 4);
        s.clockScale               = static_cast<float>(std::clamp(readInt(L"ClockLock", L"ClockScalePct", 100, path), 60, 140)) / 100.0f;
        s.ambientLockIdleMinutes   = std::clamp(readInt(L"ClockLock", L"IdleMinutes", s.ambientLockIdleMinutes, path), 0, 15);
        s.ambientLockBackdrop      = std::clamp(readInt(L"ClockLock", L"BackdropMode", s.ambientLockBackdrop, path), 0, 3);
        s.ambientLockLayout        = std::clamp(readInt(L"ClockLock", L"LayoutPreset", s.ambientLockLayout, path), 0, 2);
        s.ambientLockShowMedia     = readBool(L"ClockLock", L"ShowMedia",        s.ambientLockShowMedia, path);
        s.ambientLockShowTelemetry = readBool(L"ClockLock", L"ShowTelemetry",    s.ambientLockShowTelemetry, path);
        s.ambientLockInteractive   = readBool(L"ClockLock", L"Interactive",      s.ambientLockInteractive, path);
        s.ambientLockBurnInShift   = readBool(L"ClockLock", L"BurnInShift",      s.ambientLockBurnInShift, path);

        s.desktopLiveLyricsMode    = readBool(L"LiveLyrics", L"Enabled",         s.desktopLiveLyricsMode, path);
        s.liveLyricsStyle          = std::clamp(readInt(L"LiveLyrics", L"Style", s.liveLyricsStyle, path), 0, 4);
        s.liveLyricsColorTheme     = std::clamp(readInt(L"LiveLyrics", L"ColorTheme", s.liveLyricsColorTheme, path), 0, 7);
        s.liveLyricsScale          = static_cast<float>(std::clamp(readInt(L"LiveLyrics", L"ScalePct", 100, path), 70, 140)) / 100.0f;
        s.liveLyricsOffsetMs       = std::clamp(readInt(L"LiveLyrics", L"OffsetMs", 0, path), -2000, 2000);
        s.liveLyricsBackdrop       = readBool(L"LiveLyrics", L"Backdrop",        s.liveLyricsBackdrop, path);

        s.telemetryDesktopEnabled  = readBool(L"Telemetry", L"DesktopEnabled",   s.telemetryDesktopEnabled, path);
        s.telemetryDesktopPosition = std::clamp(readInt(L"Telemetry", L"DesktopPosition", s.telemetryDesktopPosition, path), 0, 4);
        s.telemetryScale           = static_cast<float>(std::clamp(readInt(L"Telemetry", L"ScalePct", 100, path), 60, 140)) / 100.0f;

        wchar_t cityBuf[128]       = {};
        GetPrivateProfileStringW(L"Weather", L"City", L"", cityBuf, ARRAYSIZE(cityBuf), path.c_str());
        s.weatherCity              = cityBuf;

        s.enableVolumeHud          = readBool(L"HUDs", L"EnableVolumeHud",       s.enableVolumeHud, path);
        s.enableBatteryHud         = readBool(L"HUDs", L"EnableBatteryHud",      s.enableBatteryHud, path);
        s.enableDeviceHud          = readBool(L"HUDs", L"EnableDeviceHud",       s.enableDeviceHud, path);
        s.enableMicIndicator       = readBool(L"HUDs", L"EnableMicIndicator",    s.enableMicIndicator, path);
        s.enableCamIndicator       = readBool(L"HUDs", L"EnableCamIndicator",    s.enableCamIndicator, path);

        s.liveLyricsOpacity        = static_cast<float>(std::clamp(readInt(L"LiveLyrics", L"OpacityPct", 95, path), 20, 100)) / 100.0f;

        s.enableCalendar = readInt(L"Modules", L"EnableCalendar", s.enableCalendar ? 1 : 0, path) != 0;

        s.beatGlowMonitorIndex    = std::max(-1, readInt(L"BeatGlow", L"MonitorIndex", s.beatGlowMonitorIndex, path));
        s.desktopMonitorIndex     = std::max(-1, readInt(L"DesktopLayer", L"MonitorIndex", s.desktopMonitorIndex, path));
        s.ambientLockMonitorIndex = std::max(-1, readInt(L"ClockLock", L"MonitorIndex", s.ambientLockMonitorIndex, path));

        s.batterySaverMode         = std::clamp(readInt(L"General", L"BatterySaverMode", s.batterySaverMode, path), 0, 2);

        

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
        writeInt(L"Modules", L"EnableClipboardHistory", s.enableClipboardHistory ? 1 : 0, path);

        writeInt(L"Appearance", L"TaskbarMode",     s.taskbarMode, path);

        writeInt(L"BeatGlow", L"Style",             s.beatGlowMode, path);
        writeInt(L"BeatGlow", L"Reactivity",        s.beatGlowReactivity, path);
        writeInt(L"BeatGlow", L"ThicknessPx",       static_cast<int>(std::round(s.beatGlowThickness)), path);
        writeInt(L"BeatGlow", L"OpacityPct",        static_cast<int>(std::round(s.beatGlowOpacity * 100.0f)), path);
        writeInt(L"BeatGlow", L"OutlineNotch",      s.beatGlowOutlineNotch ? 1 : 0, path);
        writeInt(L"BeatGlow", L"ColorTheme",        s.beatGlowColorTheme, path);

        writeInt(L"DesktopLayer", L"Mode",            s.desktopMode, path);
        writeInt(L"DesktopLayer", L"ColorTheme",      s.desktopColorTheme, path);
        writeInt(L"DesktopLayer", L"CardStyle",       s.desktopCardStyle, path);
        writeInt(L"DesktopLayer", L"Position",        s.desktopPosition, path);
        writeInt(L"DesktopLayer", L"ScalePct",        static_cast<int>(std::round(s.desktopScale * 100.0f)), path);
        writeInt(L"DesktopLayer", L"OpacityPct",      static_cast<int>(std::round(s.desktopOpacity * 100.0f)), path);
        writeInt(L"DesktopLayer", L"AmbientBackdrop", s.desktopAmbientBackdrop ? 1 : 0, path);
        writeInt(L"DesktopLayer", L"AudioReactive",   s.desktopAudioReactive ? 1 : 0, path);
        writeInt(L"DesktopLayer", L"Particles",       s.desktopParticles ? 1 : 0, path);
        writeInt(L"DesktopLayer", L"VinylDetails",    s.desktopVinylDetails ? 1 : 0, path);
        writeInt(L"DesktopLayer", L"ShowTrackInfo",   s.desktopShowTrackInfo ? 1 : 0, path);
        writeInt(L"DesktopLayer", L"HideWhenIdle",    s.desktopHideWhenIdle ? 1 : 0, path);

        writeInt(L"ClockLock", L"DesktopClock",     s.clockDesktopEnabled ? 1 : 0, path);
        writeInt(L"ClockLock", L"ClockFace",        s.clockFace, path);
        writeInt(L"ClockLock", L"Use24Hour",        s.clock24Hour ? 1 : 0, path);
        writeInt(L"ClockLock", L"ShowSeconds",      s.clockShowSeconds ? 1 : 0, path);
        writeInt(L"ClockLock", L"ShowDate",         s.clockShowDate ? 1 : 0, path);
        writeInt(L"ClockLock", L"DesktopPosition",  s.clockDesktopPosition, path);
        writeInt(L"ClockLock", L"ClockScalePct",    static_cast<int>(std::round(s.clockScale * 100.0f)), path);
        writeInt(L"ClockLock", L"IdleMinutes",      s.ambientLockIdleMinutes, path);
        writeInt(L"ClockLock", L"BackdropMode",     s.ambientLockBackdrop, path);
        writeInt(L"ClockLock", L"LayoutPreset",     s.ambientLockLayout, path);
        writeInt(L"ClockLock", L"ShowMedia",        s.ambientLockShowMedia ? 1 : 0, path);
        writeInt(L"ClockLock", L"ShowTelemetry",    s.ambientLockShowTelemetry ? 1 : 0, path);
        writeInt(L"ClockLock", L"Interactive",      s.ambientLockInteractive ? 1 : 0, path);
        writeInt(L"ClockLock", L"BurnInShift",      s.ambientLockBurnInShift ? 1 : 0, path);

        writeInt(L"LiveLyrics", L"Enabled",         s.desktopLiveLyricsMode ? 1 : 0, path);
        writeInt(L"LiveLyrics", L"Style",           s.liveLyricsStyle, path);
        writeInt(L"LiveLyrics", L"ColorTheme",      s.liveLyricsColorTheme, path);
        writeInt(L"LiveLyrics", L"ScalePct",        static_cast<int>(std::round(s.liveLyricsScale * 100.0f)), path);
        writeInt(L"LiveLyrics", L"OffsetMs",        s.liveLyricsOffsetMs, path);
        writeInt(L"LiveLyrics", L"Backdrop",        s.liveLyricsBackdrop ? 1 : 0, path);

        writeInt(L"Telemetry", L"DesktopEnabled",   s.telemetryDesktopEnabled ? 1 : 0, path);
        writeInt(L"Telemetry", L"DesktopPosition",  s.telemetryDesktopPosition, path);
        writeInt(L"Telemetry", L"ScalePct",         static_cast<int>(std::round(s.telemetryScale * 100.0f)), path);

        WritePrivateProfileStringW(L"Weather", L"City", s.weatherCity.c_str(), path.c_str());

        writeInt(L"HUDs", L"EnableVolumeHud",       s.enableVolumeHud ? 1 : 0, path);
        writeInt(L"HUDs", L"EnableBatteryHud",      s.enableBatteryHud ? 1 : 0, path);
        writeInt(L"HUDs", L"EnableDeviceHud",       s.enableDeviceHud ? 1 : 0, path);
        writeInt(L"HUDs", L"EnableMicIndicator",    s.enableMicIndicator ? 1 : 0, path);
        writeInt(L"HUDs", L"EnableCamIndicator",    s.enableCamIndicator ? 1 : 0, path);

        writeInt(L"LiveLyrics", L"OpacityPct", static_cast<int>(std::round(s.liveLyricsOpacity * 100.0f)), path);

        writeInt(L"Modules", L"EnableCalendar", s.enableCalendar ? 1 : 0, path);

        writeInt(L"BeatGlow", L"MonitorIndex",     s.beatGlowMonitorIndex, path);
        writeInt(L"DesktopLayer", L"MonitorIndex", s.desktopMonitorIndex, path);
        writeInt(L"ClockLock", L"MonitorIndex",    s.ambientLockMonitorIndex, path);

        writeInt(L"General", L"BatterySaverMode",   s.batterySaverMode, path);
    }

    void applyStartWithWindows(bool enable) {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
            0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS) {
            return;
        }

        RegDeleteValueW(hKey, L"WinNotch");
        if (enable) {
            wchar_t exePath[MAX_PATH] = {};
            if (GetModuleFileNameW(nullptr, exePath, ARRAYSIZE(exePath)) > 0) {
                std::wstring quoted = std::wstring(L"\"") + exePath + L"\"";
                RegSetValueExW(hKey, L"Viz-Notch", 0, REG_SZ,
                    reinterpret_cast<const BYTE*>(quoted.c_str()),
                    static_cast<DWORD>((quoted.size() + 1) * sizeof(wchar_t)));
            }
        } else {
            RegDeleteValueW(hKey, L"Viz-Notch");
        }
        RegCloseKey(hKey);
    }
}