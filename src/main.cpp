#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <dbt.h>
#include <dwmapi.h>
#include <objbase.h>
#include <shellapi.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "spring.hpp"
#include "renderer.hpp"
#include "fullscreen.hpp"
#include "tray.hpp"
#include "media.hpp"
#include "volume.hpp"
#include "battery.hpp"
#include "audio_status.hpp"
#include "weather.hpp"
#include "app_mixer.hpp"
#include "chikoo.hpp"
#include "pomodoro.hpp"
#include "clipboard_history.hpp"
#include "calendar_service.hpp"
#include "settings.hpp"
#include "monitors.hpp"
#include "settings_window.hpp"
#include "taskbar.hpp"
#include "beat_detector.hpp"
#include "beat_glow.hpp"
#include "bluetooth_monitor.hpp"
#include "desktop_layer.hpp"
#include "ambient_lock.hpp"
#include "lyrics_service.hpp"
#include "system_telemetry.hpp"
#include "updater.hpp"

namespace {
    constexpr float kCanvasLogicalW = 640.0f;
    constexpr float kCanvasLogicalH = 270.0f;

    constexpr UINT_PTR kHoverTimerId       = 1;
    constexpr UINT_PTR kWindowStateTimerId = 2;
    constexpr UINT_PTR kVolumeHudTimerId   = 3;
    constexpr UINT_PTR kBatteryHudTimerId  = 4;
    constexpr UINT_PTR kDeviceHudTimerId   = 5;

    constexpr int kHotkeyAmbientLock       = 101;

    constexpr UINT kVolumeHudDurationMs  = 1600;
    constexpr UINT kBatteryHudDurationMs = 2200;
    constexpr UINT kDeviceHudDurationMs  = 2400;

    // GUID_DEVINTERFACE_USB_DEVICE {A5DCBF10-6530-11D2-901F-00C04FB951ED}
    constexpr GUID kGuidDevinterfaceUsbDevice = {
        0xA5DCBF10, 0x6530, 0x11D2,
        { 0x90, 0x1F, 0x00, 0xC0, 0x4F, 0xB9, 0x51, 0xED }
    };

    template <typename T>
    T clampSafe(T val, T lo, T hi) {
        if (hi < lo) return lo;
        return std::clamp(val, lo, hi);
    }

    enum class NotchMode {
        Hidden,
        Slit,
        Idle,
        VolumeHud,
        BatteryHud,
        DeviceHud,
        Peek,
        Expanded
    };

    struct AppState {
        HINSTANCE hInstance = nullptr;
        HWND hwnd = nullptr;
        HMONITOR hMonitor = nullptr;
        HDEVNOTIFY usbNotifyHandle = nullptr;
        UINT msgTaskbarCreated = 0;
        float dpi = 96.0f;
        float refreshHz = 60.0f;
        int winLeft = 0;
        int winTop = 0;

        AppSettings settings;
        std::vector<MonitorEntry> monitors;
        SettingsWindow settingsWin;

        NotchMode mode = NotchMode::Idle;
        bool isClickThrough = true;
        bool isAnimating = true;
        bool isWindowHidden = false;

        bool autoHideFullscreen = true;
        bool slimOnMaximized = true;
        bool manuallyHidden = false;
        bool fullscreenDetected = false;
        bool maximizedDetected = false;

        bool fullscreenBeatGlow = false;
        bool fullscreenDesktop = false;

        MediaSnapshot media;
        MediaButton hoveredButton = MediaButton::None;
        bool isScrubbing = false;
        int64_t scrubTargetMs = 0;
        float animTime = 0.0f;

        VolumeSnapshot volume;
        bool volumeHudVisible = false;

        BatterySnapshot battery;
        bool batteryHudVisible = false;
        int batteryPollTick = 0;

        AudioStatusSnapshot audioStatus;
        std::wstring lastAudioDeviceName;
        bool deviceHudVisible = false;
        uint64_t deviceHudShownTickMs = 0;
        int audioPollTick = 0;

        BluetoothSnapshot btStatus;
        uint64_t lastHandledBtSeq = 0;
        bool btToastActive = false;
        std::wstring btToastTitle;
        std::wstring btToastStatus;
        bool btToastPositive = true;

        std::wstring lastUsbDeviceName;
        bool lastUsbConnected = false;
        uint64_t lastUsbEventTickMs = 0;

        int activeTab = 0; // 0 = Media, 1 = Weather, 2 = Mixer, 3 = Chikoo, 4 = Focus, 5 = Clips, 6 = Cal
        bool isSwipingTab = false;
        float swipeStartX = 0.0f;
        float swipeStartTab = 0.0f;
        bool swipeMoved = false;

        bool powerSaverActive = false;
        uint64_t lastThrottledRenderMs = 0;

        WeatherSnapshot weather;
        std::wstring lastWeatherCity;
        int draggingMixerRow = -1;
        int mixerPollTick = 0;
        int calendarPollTick = 0;

        Spring width{ 204.0f, 204.0f, 0.0f, 270.0f, 22.5f };
        Spring height{ 40.0f, 40.0f, 0.0f, 230.0f, 20.5f };
        Spring bottomRadius{ 17.0f, 17.0f, 0.0f, 240.0f, 21.5f };
        Spring earRadius{ 11.0f, 11.0f, 0.0f, 240.0f, 21.5f };
        Spring borderOpacity{ 0.06f, 0.06f, 0.0f, 180.0f, 24.0f };
        Spring offsetY{ 0.0f, 0.0f, 0.0f, 280.0f, 25.0f };

        Spring volumeDisplayPct{ 0.0f, 0.0f, 0.0f, 300.0f, 27.0f };
        Spring volumeHudAlphaPct{ 0.0f, 0.0f, 0.0f, 220.0f, 26.0f };
        Spring batteryDisplayPct{ 100.0f, 100.0f, 0.0f, 240.0f, 25.0f };
        Spring batteryHudAlphaPct{ 0.0f, 0.0f, 0.0f, 220.0f, 26.0f };
        Spring deviceHudAlphaPct{ 0.0f, 0.0f, 0.0f, 220.0f, 26.0f };
        Spring tabSlide{ 0.0f, 0.0f, 0.0f, 260.0f, 23.0f };
        Spring keycapPress{ 0.0f, 0.0f, 0.0f, 480.0f, 26.0f };
        Spring chikooBubblePct{ 0.0f, 0.0f, 0.0f, 260.0f, 21.5f };

        Renderer renderer;
        TrayIcon tray;
        MediaController mediaCtrl;
        VolumeMonitor volumeMon;
        BatteryMonitor batteryMon;
        AudioStatusMonitor audioStatusMon;
        BluetoothMonitor btMonitor;
        WeatherService weatherSvc;
        AppMixer appMixer;
        TaskbarStyler taskbarStyler;
        ChikooMonitor chikoo;
        PomodoroTimer pomodoro;
        ClipboardHistory clipboard;
        CalendarService calendarSvc;
        BeatDetector beatDetector;
        BeatGlowOverlay beatGlow;
        DesktopLayerOverlay desktopLayer;
        AmbientLockOverlay ambientLock;
        LyricsService lyricsSvc;
        SystemTelemetryMonitor telemetryMon;
        UpdateChecker updater;
    } g_app;

    using PFN_WaitForCompositorClock = DWORD(WINAPI*)(UINT, const HANDLE*, DWORD);
    PFN_WaitForCompositorClock g_waitCompositorClock = nullptr;

    void initDisplayPacer() {
        HMODULE hDcomp = GetModuleHandleW(L"dcomp.dll");
        if (!hDcomp) hDcomp = LoadLibraryW(L"dcomp.dll");
        if (hDcomp) {
            g_waitCompositorClock = reinterpret_cast<PFN_WaitForCompositorClock>(
                GetProcAddress(hDcomp, "DCompositionWaitForCompositorClock"));
        }
    }

    void refreshDisplayRate() {
        float hz = 60.0f;
        if (g_app.hMonitor) {
            MONITORINFOEXW mi = {};
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(g_app.hMonitor, &mi)) {
                DEVMODEW dm = {};
                dm.dmSize = sizeof(dm);
                if (EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) &&
                    dm.dmDisplayFrequency >= 30 && dm.dmDisplayFrequency <= 500) {
                    hz = static_cast<float>(dm.dmDisplayFrequency);
                }
            }
        }
        DWM_TIMING_INFO ti = {};
        ti.cbSize = sizeof(ti);
        if (hz <= 60.0f && SUCCEEDED(DwmGetCompositionTimingInfo(nullptr, &ti)) &&
            ti.rateRefresh.uiDenominator > 0) {
            float dwmHz = static_cast<float>(ti.rateRefresh.uiNumerator) /
                          static_cast<float>(ti.rateRefresh.uiDenominator);
            if (dwmHz >= 30.0f && dwmHz <= 500.0f) hz = dwmHz;
        }
        g_app.refreshHz = hz;
    }

    void waitForDisplayVSync() {
        if (g_waitCompositorClock) {
            g_waitCompositorClock(0, nullptr, 50);
        } else {
            DwmFlush();
        }
    }

    bool shouldRunBeatDetector() {
        return (g_app.settings.beatGlowMode != 0) ||
               (g_app.settings.desktopMode != 0 && g_app.settings.desktopAudioReactive) ||
               (g_app.settings.desktopLiveLyricsMode &&
                g_app.settings.liveLyricsStyle == static_cast<int>(LiveLyricsStyle::Constellation));
    }

    std::wstring resolveUsbFriendlyName(const wchar_t* dbccName) {
        if (!dbccName || !dbccName[0]) return L"USB Device";

        std::wstring raw(dbccName);
        size_t start = raw.find(L"\\\\?\\");
        if (start != std::wstring::npos) raw = raw.substr(start + 4);
        size_t guidPos = raw.find(L"#{");
        if (guidPos != std::wstring::npos) raw = raw.substr(0, guidPos);

        for (wchar_t& ch : raw) {
            if (ch == L'#') ch = L'\\';
        }

        std::wstring regPath = L"SYSTEM\\CurrentControlSet\\Enum\\" + raw;
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, regPath.c_str(), 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
            wchar_t buf[256] = {};
            DWORD bufSize = sizeof(buf);
            DWORD type = 0;
            std::wstring result;

            if (RegQueryValueExW(hKey, L"FriendlyName", nullptr, &type,
                    reinterpret_cast<LPBYTE>(buf), &bufSize) == ERROR_SUCCESS &&
                (type == REG_SZ || type == REG_EXPAND_SZ) && buf[0] != L'\0') {
                result = buf;
            } else {
                bufSize = sizeof(buf);
                if (RegQueryValueExW(hKey, L"DeviceDesc", nullptr, &type,
                        reinterpret_cast<LPBYTE>(buf), &bufSize) == ERROR_SUCCESS &&
                    (type == REG_SZ || type == REG_EXPAND_SZ) && buf[0] != L'\0') {
                    result = buf;
                    size_t semi = result.rfind(L';');
                    if (semi != std::wstring::npos && semi + 1 < result.size()) {
                        result = result.substr(semi + 1);
                    }
                }
            }
            RegCloseKey(hKey);
            if (!result.empty()) return result;
        }
        return L"USB Device";
    }

    bool shouldBeHidden() {
        return g_app.manuallyHidden || (g_app.autoHideFullscreen && g_app.fullscreenDetected);
    }

    bool useHoverSlitOnMaximized() {
        return g_app.slimOnMaximized && g_app.maximizedDetected;
    }

    float idleWidthTarget() {
        if (g_app.media.hasMedia) return 256.0f;
        bool showDev = g_app.settings.enableDeviceHud && g_app.audioStatus.isPersonalDevice;
        bool showMic = g_app.settings.enableMicIndicator && g_app.audioStatus.micActive;
        bool showCam = g_app.settings.enableCamIndicator && g_app.audioStatus.camActive;
        bool showWx  = g_app.settings.enableWeather && g_app.settings.showIdleWeather && g_app.weather.valid;
        auto calSnap = g_app.calendarSvc.getSnapshot();
        bool showCal = g_app.settings.enableCalendar && calSnap.hasUpcoming &&
                       (calSnap.nextEvent.isLive || calSnap.nextEvent.minutesUntilStart <= 60);
        if (showDev || showMic || showCam || showWx || showCal ||
            (g_app.btStatus.radioAvailable && g_app.btStatus.radioOn) ||
            g_app.pomodoro.getSnapshot().isActive) {
            return 244.0f;
        }
        return 204.0f;
    }

    int64_t livePlaybackPositionMs() {
        if (g_app.isScrubbing) return g_app.scrubTargetMs;
        if (!g_app.media.hasMedia || g_app.media.durationMs <= 0) return 0;

        int64_t pos = g_app.media.positionMs;
        if (g_app.media.isPlaying && g_app.media.positionUpdatedTickMs > 0) {
            uint64_t now = GetTickCount64();
            if (now >= g_app.media.positionUpdatedTickMs) {
                pos += static_cast<int64_t>(now - g_app.media.positionUpdatedTickMs);
            }
        }
        return clampSafe<int64_t>(pos, 0, g_app.media.durationMs);
    }

    NotchVisualState currentVisualState() {
        NotchVisualState s;
        s.width                = std::max(1.0f, g_app.width.value);
        s.height               = std::max(1.0f, g_app.height.value);
        s.bottomRadius         = std::max(0.0f, g_app.bottomRadius.value);
        s.earRadius            = std::max(0.0f, g_app.earRadius.value);
        s.borderOpacity        = clampSafe(g_app.borderOpacity.value, 0.0f, 1.0f);
        s.offsetY              = g_app.offsetY.value;

        s.hasMedia             = g_app.media.hasMedia;
        s.isPlaying            = g_app.media.isPlaying;
        s.title                = g_app.media.title;
        s.artist               = g_app.media.artist;
        s.sourceApp            = g_app.media.sourceApp;

        s.durationMs           = g_app.media.durationMs;
        s.positionMs           = livePlaybackPositionMs();
        s.sessionCount         = g_app.media.sessionCount;
        s.sessionIndex         = g_app.media.sessionIndex;

        s.hoveredButton        = g_app.hoveredButton;
        s.isScrubbing          = g_app.isScrubbing;

        s.volumeLevel          = clampSafe(g_app.volumeDisplayPct.value / 100.0f, 0.0f, 1.0f);
        s.volumeMuted          = g_app.volume.muted;
        s.volumeHudAlpha       = clampSafe(g_app.volumeHudAlphaPct.value / 100.0f, 0.0f, 1.0f);

        s.hasBattery           = g_app.settings.enableBatteryHud && g_app.battery.hasBattery;
        s.batteryLevel         = clampSafe(g_app.batteryDisplayPct.value / 100.0f, 0.0f, 1.0f);
        s.batteryPercent       = g_app.battery.percent;
        s.batteryPluggedIn     = g_app.battery.isPluggedIn;
        s.batteryCharging      = g_app.battery.isCharging;
        s.batteryLow           = g_app.battery.isLow;
        s.batteryCritical      = g_app.battery.isCritical;
        s.batteryHudAlpha      = clampSafe(g_app.batteryHudAlphaPct.value / 100.0f, 0.0f, 1.0f);

        s.audioDeviceKind      = g_app.audioStatus.deviceKind;
        s.audioDeviceName      = g_app.audioStatus.deviceName;
        s.audioDeviceConnected = g_app.settings.enableDeviceHud && g_app.audioStatus.isPersonalDevice;
        s.deviceHudAlpha       = clampSafe(g_app.deviceHudAlphaPct.value / 100.0f, 0.0f, 1.0f);

        s.micActive            = g_app.settings.enableMicIndicator && g_app.audioStatus.micActive;
        s.micAppName           = g_app.audioStatus.micAppName;
        s.camActive            = g_app.settings.enableCamIndicator && g_app.audioStatus.camActive;
        s.camAppName           = g_app.audioStatus.camAppName;

        s.activeTab            = g_app.activeTab;
        s.tabSlide             = g_app.tabSlide.value;
        s.useFahrenheit        = g_app.settings.useFahrenheit;

        s.btAvailable          = g_app.btStatus.radioAvailable;
        s.btEnabled            = g_app.btStatus.radioOn;
        s.btToastActive        = g_app.btToastActive;
        s.btToastTitle         = g_app.btToastTitle;
        s.btToastStatus        = g_app.btToastStatus;
        s.btToastPositive      = g_app.btToastPositive;
        s.btBatteryDevice      = g_app.btStatus.primaryBatteryDevice;
        s.btBatteryPercent     = g_app.btStatus.primaryBatteryPercent;

        if (g_app.settings.enableWeather &&
            (g_app.mode == NotchMode::Expanded || g_app.settings.showIdleWeather)) {
            s.weather = g_app.weather;
        } else {
            s.weather = WeatherSnapshot{};
            s.weather.isLoading = false;
        }

        s.mixerApps            = g_app.settings.enableMixer
                                     ? g_app.appMixer.getSessions()
                                     : std::vector<AppAudioSession>{};
        s.draggingMixerRow     = g_app.draggingMixerRow;

        s.chikoo               = g_app.chikoo.getSnapshot();
        s.keycapPress          = clampSafe(g_app.keycapPress.value, 0.0f, 1.0f);
        s.chikooBubbleAlpha    = clampSafe(g_app.chikooBubblePct.value / 100.0f, 0.0f, 1.0f);

        s.pomodoro             = g_app.pomodoro.getSnapshot();

        s.clipboardEnabled     = g_app.settings.enableClipboardHistory;
        s.clipboard            = g_app.settings.enableClipboardHistory
                                     ? g_app.clipboard.getSnapshot()
                                     : ClipboardSnapshot{};

        s.calendarEnabled      = g_app.settings.enableCalendar;
        s.calendar             = g_app.settings.enableCalendar
                                     ? g_app.calendarSvc.getSnapshot()
                                     : CalendarSnapshot{};

        s.animTime             = g_app.animTime;
        return s;
    }

    void updateClickThrough(bool clickThrough) {
        if (g_app.isClickThrough == clickThrough) return;
        g_app.isClickThrough = clickThrough;

        LONG_PTR exStyle = GetWindowLongPtr(g_app.hwnd, GWL_EXSTYLE);
        if (clickThrough) {
            exStyle |= WS_EX_TRANSPARENT;
        } else {
            exStyle &= ~WS_EX_TRANSPARENT;
        }
        SetWindowLongPtr(g_app.hwnd, GWL_EXSTYLE, exStyle);
        SetWindowPos(g_app.hwnd, nullptr, 0, 0, 0, 0,
                     SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }

    void setActiveTab(int tab) {
        g_app.activeTab = clampSafe(tab, 0, 6);
        g_app.tabSlide.target = static_cast<float>(g_app.activeTab);
        if (g_app.activeTab == 2 && g_app.settings.enableMixer) {
            g_app.appMixer.refresh();
        }
        g_app.isAnimating = true;
    }

    void updateChikooBubbleTarget() {
        bool compactMode = (g_app.mode == NotchMode::Idle ||
                            g_app.mode == NotchMode::Peek ||
                            g_app.mode == NotchMode::VolumeHud ||
                            g_app.mode == NotchMode::BatteryHud ||
                            g_app.mode == NotchMode::DeviceHud);
        bool show = compactMode &&
                    g_app.settings.enableChikoo &&
                    g_app.settings.showChikooBubble &&
                    g_app.chikoo.getSnapshot().isTyping;
        float target = show ? 100.0f : 0.0f;
        if (std::fabs(g_app.chikooBubblePct.target - target) > 0.1f) {
            g_app.chikooBubblePct.target = target;
            g_app.isAnimating = true;
        }
    }

    void applyModeTargets(NotchMode targetMode) {
        switch (targetMode) {
        case NotchMode::Hidden:
            g_app.width.target = 204.0f;
            g_app.height.target = 40.0f;
            g_app.bottomRadius.target = 17.0f;
            g_app.earRadius.target = 11.0f;
            g_app.borderOpacity.target = 0.0f;
            g_app.offsetY.target = -54.0f;
            updateClickThrough(true);
            break;
        case NotchMode::Slit:
            g_app.width.target = 130.0f;
            g_app.height.target = 6.5f;
            g_app.bottomRadius.target = 3.0f;
            g_app.earRadius.target = 2.0f;
            g_app.borderOpacity.target = 0.24f;
            g_app.offsetY.target = 0.0f;
            break;
        case NotchMode::Idle:
            g_app.width.target = idleWidthTarget();
            g_app.height.target = 40.0f;
            g_app.bottomRadius.target = 17.0f;
            g_app.earRadius.target = 11.0f;
            g_app.borderOpacity.target = 0.07f;
            g_app.offsetY.target = 0.0f;
            break;
        case NotchMode::VolumeHud:
            g_app.width.target = 300.0f;
            g_app.height.target = 46.0f;
            g_app.bottomRadius.target = 19.0f;
            g_app.earRadius.target = 12.0f;
            g_app.borderOpacity.target = 0.16f;
            g_app.offsetY.target = 0.0f;
            break;
        case NotchMode::BatteryHud:
            g_app.width.target = 324.0f;
            g_app.height.target = 46.0f;
            g_app.bottomRadius.target = 19.0f;
            g_app.earRadius.target = 12.0f;
            g_app.borderOpacity.target = 0.16f;
            g_app.offsetY.target = 0.0f;
            break;
        case NotchMode::DeviceHud:
            g_app.width.target = 344.0f;
            g_app.height.target = 46.0f;
            g_app.bottomRadius.target = 19.0f;
            g_app.earRadius.target = 12.0f;
            g_app.borderOpacity.target = 0.16f;
            g_app.offsetY.target = 0.0f;
            break;
        case NotchMode::Peek:
            g_app.width.target = g_app.media.hasMedia ? 350.0f : 280.0f;
            g_app.height.target = 52.0f;
            g_app.bottomRadius.target = 21.0f;
            g_app.earRadius.target = 13.0f;
            g_app.borderOpacity.target = 0.14f;
            g_app.offsetY.target = 0.0f;
            break;
        case NotchMode::Expanded:
            g_app.width.target = 520.0f;
            g_app.height.target = 228.0f;
            g_app.bottomRadius.target = 28.0f;
            g_app.earRadius.target = 17.0f;
            g_app.borderOpacity.target = 0.18f;
            g_app.offsetY.target = 0.0f;
            break;
        }
        g_app.isAnimating = true;
    }

    void setNotchMode(NotchMode newMode) {
        if (g_app.mode == newMode) return;
        g_app.mode = newMode;
        updateChikooBubbleTarget();

        if (newMode == NotchMode::Peek || newMode == NotchMode::Expanded) {
            if (g_app.batteryHudVisible) {
                KillTimer(g_app.hwnd, kBatteryHudTimerId);
                g_app.batteryHudVisible = false;
                g_app.batteryHudAlphaPct.target = 0.0f;
            }
            if (g_app.deviceHudVisible) {
                KillTimer(g_app.hwnd, kDeviceHudTimerId);
                g_app.deviceHudVisible = false;
                g_app.btToastActive = false;
                g_app.deviceHudAlphaPct.target = 0.0f;
            }
        }

        if (newMode == NotchMode::Expanded) {
            if (!g_app.media.hasMedia && g_app.activeTab == 0) {
                setActiveTab(g_app.settings.defaultIdleTab);
            } else if (g_app.activeTab == 2 && g_app.settings.enableMixer) {
                g_app.appMixer.refresh();
            }
        }

        if (newMode != NotchMode::Hidden && g_app.isWindowHidden) {
            ShowWindow(g_app.hwnd, SW_SHOWNOACTIVATE);
            g_app.isWindowHidden = false;
        }
        applyModeTargets(newMode);
    }

    void dismissVolumeHud() {
        KillTimer(g_app.hwnd, kVolumeHudTimerId);
        g_app.volumeHudVisible = false;
        g_app.volumeHudAlphaPct.target = 0.0f;
        g_app.isAnimating = true;

        if (g_app.mode == NotchMode::VolumeHud) {
            setNotchMode(shouldBeHidden() ? NotchMode::Hidden : NotchMode::Idle);
        }
    }

    void dismissBatteryHud() {
        KillTimer(g_app.hwnd, kBatteryHudTimerId);
        g_app.batteryHudVisible = false;
        g_app.batteryHudAlphaPct.target = 0.0f;
        g_app.isAnimating = true;

        if (g_app.mode == NotchMode::BatteryHud) {
            setNotchMode(shouldBeHidden() ? NotchMode::Hidden : NotchMode::Idle);
        }
    }

    void dismissDeviceHud() {
        KillTimer(g_app.hwnd, kDeviceHudTimerId);
        g_app.deviceHudVisible = false;
        g_app.btToastActive = false;
        g_app.deviceHudAlphaPct.target = 0.0f;
        g_app.isAnimating = true;

        if (g_app.mode == NotchMode::DeviceHud) {
            setNotchMode(shouldBeHidden() ? NotchMode::Hidden : NotchMode::Idle);
        }
    }

    void triggerVolumeHud() {
        g_app.volume = g_app.volumeMon.getSnapshot();
        if (!g_app.volume.valid) return;

        g_app.volumeDisplayPct.target = g_app.volume.muted ? 0.0f : (g_app.volume.level * 100.0f);
        if (!g_app.settings.enableVolumeHud || shouldBeHidden()) return;

        if (g_app.deviceHudVisible &&
            (GetTickCount64() - g_app.deviceHudShownTickMs) < 1500) {
            return;
        }

        if (g_app.batteryHudVisible) dismissBatteryHud();
        if (g_app.deviceHudVisible) dismissDeviceHud();

        g_app.volumeHudVisible = true;
        g_app.volumeHudAlphaPct.target = 100.0f;
        g_app.isAnimating = true;

        if (g_app.mode != NotchMode::Expanded) {
            setNotchMode(NotchMode::VolumeHud);
        }
        SetTimer(g_app.hwnd, kVolumeHudTimerId, kVolumeHudDurationMs, nullptr);
    }

    void triggerBatteryHud() {
        if (!g_app.settings.enableBatteryHud || !g_app.battery.hasBattery || shouldBeHidden()) return;

        if (g_app.volumeHudVisible) dismissVolumeHud();
        if (g_app.deviceHudVisible) dismissDeviceHud();

        g_app.batteryHudVisible = true;
        g_app.batteryHudAlphaPct.target = 100.0f;
        g_app.isAnimating = true;

        if (g_app.mode != NotchMode::Expanded) {
            setNotchMode(NotchMode::BatteryHud);
        }
        SetTimer(g_app.hwnd, kBatteryHudTimerId, kBatteryHudDurationMs, nullptr);
    }

    void triggerDeviceHud(bool allowAnyAudio = false) {
        if (!g_app.settings.enableDeviceHud || shouldBeHidden()) return;
        if (!allowAnyAudio && !g_app.audioStatus.isPersonalDevice) return;

        if (g_app.btToastActive && g_app.deviceHudVisible &&
            (GetTickCount64() - g_app.deviceHudShownTickMs) < 2000) {
            return;
        }

        if (g_app.volumeHudVisible) dismissVolumeHud();
        if (g_app.batteryHudVisible) dismissBatteryHud();

        g_app.btToastActive = false;
        g_app.deviceHudVisible = true;
        g_app.deviceHudShownTickMs = GetTickCount64();
        g_app.deviceHudAlphaPct.target = 100.0f;
        g_app.isAnimating = true;

        if (g_app.mode != NotchMode::Expanded) {
            setNotchMode(NotchMode::DeviceHud);
        }
        SetTimer(g_app.hwnd, kDeviceHudTimerId, kDeviceHudDurationMs, nullptr);
    }

    void triggerBluetoothToast(const std::wstring& title, const std::wstring& status, bool positive) {
        if (!g_app.settings.enableDeviceHud || shouldBeHidden()) return;

        if (g_app.volumeHudVisible) dismissVolumeHud();
        if (g_app.batteryHudVisible) dismissBatteryHud();

        g_app.btToastActive = true;
        g_app.btToastTitle = title;
        g_app.btToastStatus = status;
        g_app.btToastPositive = positive;

        g_app.deviceHudVisible = true;
        g_app.deviceHudShownTickMs = GetTickCount64();
        g_app.deviceHudAlphaPct.target = 100.0f;
        g_app.isAnimating = true;

        if (g_app.mode != NotchMode::Expanded) {
            setNotchMode(NotchMode::DeviceHud);
        }
        SetTimer(g_app.hwnd, kDeviceHudTimerId, kDeviceHudDurationMs, nullptr);
    }

    void updatePowerSaverState() {
        bool nextThrottle = false;
        if (g_app.settings.batterySaverMode != 0) {
            SYSTEM_POWER_STATUS sps{};
            if (GetSystemPowerStatus(&sps) && sps.BatteryFlag != 128 && sps.BatteryFlag != 255) {
                bool onBattery   = (sps.ACLineStatus == 0);
                bool energySaver = (sps.SystemStatusFlag == 1);
                bool lowBatt     = (sps.BatteryLifePercent != 255 && sps.BatteryLifePercent <= 20);

                if (g_app.settings.batterySaverMode == 1) {
                    nextThrottle = energySaver || (onBattery && lowBatt);
                } else if (g_app.settings.batterySaverMode == 2) {
                    nextThrottle = onBattery || energySaver;
                }
            }
        }

        if (nextThrottle != g_app.powerSaverActive) {
            g_app.powerSaverActive = nextThrottle;
            if (g_app.hwnd) {
                SetTimer(g_app.hwnd, kHoverTimerId, nextThrottle ? 33 : 10, nullptr);
            }
            if (shouldRunBeatDetector() && !(nextThrottle && g_app.battery.isCritical)) {
                g_app.beatDetector.start();
            } else {
                g_app.beatDetector.stop();
            }
            g_app.isAnimating = true;
        }
    }

    void checkBatteryStatus() {
        BatteryEvent ev = g_app.batteryMon.poll();
        g_app.battery = g_app.batteryMon.getSnapshot();
        if (g_app.battery.hasBattery) {
            float targetPct = static_cast<float>(g_app.battery.percent);
            if (std::fabs(g_app.batteryDisplayPct.target - targetPct) > 0.1f) {
                g_app.batteryDisplayPct.target = targetPct;
                g_app.isAnimating = true;
            }
            if (ev != BatteryEvent::None) {
                triggerBatteryHud();
            }
        }
        updatePowerSaverState();
    }

    bool checkAudioDevice(bool fromEndpointChangeEvent = false) {
        AudioDeviceEvent ev = g_app.audioStatusMon.pollOutputDevice();
        g_app.audioStatus = g_app.audioStatusMon.getSnapshot();

        bool nameChanged = !g_app.audioStatus.deviceName.empty() &&
                           (g_app.audioStatus.deviceName != g_app.lastAudioDeviceName);
        if (!g_app.audioStatus.deviceName.empty()) {
            g_app.lastAudioDeviceName = g_app.audioStatus.deviceName;
        }

        if (ev == AudioDeviceEvent::PersonalDeviceConnected) {
            triggerDeviceHud(false);
            return true;
        }
        if (fromEndpointChangeEvent && nameChanged) {
            triggerDeviceHud(true);
            return true;
        }
        if (ev == AudioDeviceEvent::PersonalDeviceDisconnected) {
            if (!g_app.btToastActive) {
                dismissDeviceHud();
            }
            applyModeTargets(g_app.mode);
        }
        return false;
    }

    void checkPrivacyStatus() {
        bool micChanged = g_app.audioStatusMon.pollMicrophone();
        bool camChanged = g_app.audioStatusMon.pollCamera();
        if (micChanged || camChanged) {
            g_app.audioStatus = g_app.audioStatusMon.getSnapshot();
            applyModeTargets(g_app.mode);
            g_app.isAnimating = true;
        }
    }

    void syncVisibilityState() {
        if (shouldBeHidden()) {
            dismissVolumeHud();
            dismissBatteryHud();
            dismissDeviceHud();
            setNotchMode(NotchMode::Hidden);
            return;
        }

        if (g_app.mode == NotchMode::Hidden) {
            setNotchMode(NotchMode::Idle);
        } else if (g_app.mode == NotchMode::Slit && !useHoverSlitOnMaximized()) {
            setNotchMode(NotchMode::Idle);
        }
    }

    int resolveLayerMonitorIndex(int layerPref) {
        if (g_app.monitors.empty()) return 0;
        int maxIdx = static_cast<int>(g_app.monitors.size()) - 1;
        if (layerPref < 0) {
            return clampSafe(g_app.settings.monitorIndex, 0, maxIdx);
        }
        return clampSafe(layerPref, 0, maxIdx);
    }

    float getMonitorDpi(HMONITOR hMon, float fallbackDpi) {
        UINT dpiX = 96, dpiY = 96;
        using PFN_GetDpiForMonitor = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
        static auto pGetDpi = reinterpret_cast<PFN_GetDpiForMonitor>(
            GetProcAddress(LoadLibraryW(L"Shcore.dll"), "GetDpiForMonitor"));
        if (pGetDpi && hMon && SUCCEEDED(pGetDpi(hMon, 0 /* MDT_EFFECTIVE_DPI */, &dpiX, &dpiY)) && dpiX >= 48) {
            return static_cast<float>(dpiX);
        }
        return fallbackDpi;
    }

    void repositionToMonitor(int requestedIndex, float dpiOverride = 0.0f) {
        g_app.monitors = enumerateMonitors();
        if (g_app.monitors.empty() || !g_app.hwnd) return;

        int idx = clampSafe(requestedIndex, 0, static_cast<int>(g_app.monitors.size()) - 1);
        g_app.settings.monitorIndex = idx;
        const auto& mon = g_app.monitors[idx];
        g_app.hMonitor = mon.handle;
        refreshDisplayRate();

        float newDpi = dpiOverride;
        if (newDpi < 48.0f) {
            float sysDpi = static_cast<float>(GetDpiForSystem());
            if (sysDpi < 48.0f) sysDpi = 96.0f;
            newDpi = getMonitorDpi(mon.handle, sysDpi);
        }
        if (newDpi < 48.0f) newDpi = 96.0f;

        int monW = mon.rect.right - mon.rect.left;
        int physW = static_cast<int>(std::round(kCanvasLogicalW * newDpi / 96.0f));
        int physH = static_cast<int>(std::round(kCanvasLogicalH * newDpi / 96.0f));
        g_app.winLeft = mon.rect.left + (monW - physW) / 2;
        g_app.winTop  = mon.rect.top;

        RECT prevRc = {};
        GetClientRect(g_app.hwnd, &prevRc);
        bool sizeChanged = ((prevRc.right - prevRc.left) != physW) ||
                           ((prevRc.bottom - prevRc.top) != physH);
        bool dpiChanged  = (std::fabs(newDpi - g_app.dpi) > 0.5f);

        SetWindowPos(g_app.hwnd, HWND_TOPMOST,
                     g_app.winLeft, g_app.winTop, physW, physH,
                     SWP_NOACTIVATE | SWP_FRAMECHANGED);

        if (sizeChanged || dpiChanged) {
            // Reset WS_EX_LAYERED so DWM rebuilds hit-test bounds for the new physical size
            LONG_PTR exStyle = GetWindowLongPtrW(g_app.hwnd, GWL_EXSTYLE);
            SetWindowLongPtrW(g_app.hwnd, GWL_EXSTYLE, exStyle & ~WS_EX_LAYERED);
            SetWindowLongPtrW(g_app.hwnd, GWL_EXSTYLE, exStyle | WS_EX_LAYERED);
            SetWindowPos(g_app.hwnd, HWND_TOPMOST,
                         g_app.winLeft, g_app.winTop, physW, physH,
                         SWP_NOACTIVATE | SWP_FRAMECHANGED);

            g_app.dpi = newDpi;
            g_app.renderer.resize(static_cast<UINT>(physW), static_cast<UINT>(physH), g_app.dpi);
        }

        int bgIdx   = resolveLayerMonitorIndex(g_app.settings.beatGlowMonitorIndex);
        int dlIdx   = resolveLayerMonitorIndex(g_app.settings.desktopMonitorIndex);
        int lockIdx = resolveLayerMonitorIndex(g_app.settings.ambientLockMonitorIndex);

        const auto& bgMon   = g_app.monitors[bgIdx];
        const auto& dlMon   = g_app.monitors[dlIdx];
        const auto& lockMon = g_app.monitors[lockIdx];

        g_app.beatGlow.setMonitorRect(bgMon.rect);
        g_app.desktopLayer.setMonitorRect(dlMon.rect, getMonitorDpi(dlMon.handle, g_app.dpi));
        g_app.ambientLock.setMonitorRect(lockMon.rect, getMonitorDpi(lockMon.handle, g_app.dpi));
        g_app.settingsWin.refreshMonitors(g_app.monitors);
        g_app.isAnimating = true;
    }

    void syncTaskbarStyle(bool force = false) {
        static int lastMode = -1;
        static bool lastHasMedia = false;
        static int lastR = -1, lastG = -1, lastB = -1;

        int modeInt = clampSafe(g_app.settings.taskbarMode, 0, 3);
        D2D1_COLOR_F accent = g_app.renderer.getAccentColor();
        int r = static_cast<int>(std::round(accent.r * 255.0f));
        int g = static_cast<int>(std::round(accent.g * 255.0f));
        int b = static_cast<int>(std::round(accent.b * 255.0f));

        if (!force &&
            modeInt == lastMode &&
            g_app.media.hasMedia == lastHasMedia &&
            r == lastR && g == lastG && b == lastB) {
            return;
        }

        lastMode = modeInt;
        lastHasMedia = g_app.media.hasMedia;
        lastR = r; lastG = g; lastB = b;

        auto mode = static_cast<TaskbarMode>(modeInt);
        g_app.taskbarStyler.apply(mode, accent.r, accent.g, accent.b, g_app.media.hasMedia);
    }

    float beatGlowReactivityScale() {
        switch (g_app.settings.beatGlowReactivity) {
        case 0: return 0.55f;
        case 1: return 0.88f;
        case 2: return 1.18f;
        case 3: return 1.48f;
        default: return 0.88f;
        }
    }

    NotchOutlineParams currentNotchOutline() {
        NotchOutlineParams o;
        if (g_app.monitors.empty()) return o;

        int notchIdx = resolveLayerMonitorIndex(-1);
        int bgIdx    = resolveLayerMonitorIndex(g_app.settings.beatGlowMonitorIndex);
        if (bgIdx != notchIdx) {
            o.visible = false;
            return o;
        }

        const RECT& monRect = g_app.monitors[notchIdx].rect;
        const float scale = g_app.dpi / 96.0f;

        o.visible      = (g_app.mode != NotchMode::Hidden && !g_app.isWindowHidden);
        o.centerX      = static_cast<float>(g_app.winLeft - monRect.left) + (kCanvasLogicalW * 0.5f) * scale;
        o.width        = std::max(1.0f, g_app.width.value) * scale;
        o.height       = std::max(1.0f, g_app.height.value) * scale;
        o.earRadius    = std::max(0.0f, g_app.earRadius.value) * scale;
        o.bottomRadius = std::max(0.0f, g_app.bottomRadius.value) * scale;
        o.offsetY      = g_app.offsetY.value * scale;
        return o;
    }

    void applySettingsLive() {
        g_app.autoHideFullscreen = g_app.settings.autoHideFullscreen;
        g_app.slimOnMaximized    = g_app.settings.slimOnMaximized;
        SettingsStore::applyStartWithWindows(g_app.settings.startWithWindows);

        if (g_app.settings.enableChikoo) {
            g_app.chikoo.initialize(g_app.hwnd);
        } else {
            g_app.chikoo.shutdown();
            g_app.chikoo.resetStats();
        }

        if (g_app.settings.enableClipboardHistory) {
            g_app.clipboard.initialize(g_app.hwnd);
        } else {
            g_app.clipboard.shutdown();
        }

        if (g_app.settings.enableCalendar) {
            g_app.calendarSvc.tick(true);
        }

        updatePowerSaverState();

        if (shouldRunBeatDetector() && !(g_app.powerSaverActive && g_app.battery.isCritical)) {
            g_app.beatDetector.start();
        } else {
            g_app.beatDetector.stop();
        }

        if (g_app.settings.telemetryDesktopEnabled || g_app.settings.ambientLockShowTelemetry) {
            g_app.telemetryMon.start();
        } else {
            g_app.telemetryMon.stop();
        }

        syncTaskbarStyle(true);

        if (g_app.settings.enableWeather) {
            if (g_app.settings.weatherCity != g_app.lastWeatherCity) {
                g_app.lastWeatherCity = g_app.settings.weatherCity;
                g_app.weatherSvc.stop();
                g_app.weatherSvc.setManualCity(g_app.settings.weatherCity);
                g_app.weather = WeatherSnapshot{};
            }
            g_app.weatherSvc.start(g_app.hwnd);
        } else {
            g_app.weatherSvc.stop();
            g_app.weather = WeatherSnapshot{};
            g_app.weather.isLoading = false;
        }

        if (!g_app.settings.enableVolumeHud && g_app.volumeHudVisible) dismissVolumeHud();
        if (!g_app.settings.enableBatteryHud && g_app.batteryHudVisible) dismissBatteryHud();
        if (!g_app.settings.enableDeviceHud && g_app.deviceHudVisible) dismissDeviceHud();

        repositionToMonitor(g_app.settings.monitorIndex);
        updateChikooBubbleTarget();
        syncVisibilityState();
        applyModeTargets(g_app.mode);
        g_app.isAnimating = true;
    }

    bool getCursorLogicalPos(float& lx, float& ly) {
        POINT pt;
        if (!GetCursorPos(&pt) || !g_app.hwnd) return false;
        if (!ScreenToClient(g_app.hwnd, &pt)) return false;
        RECT rc = {};
        GetClientRect(g_app.hwnd, &rc);
        float physW = std::max<float>(1.0f, static_cast<float>(rc.right - rc.left));
        float physH = std::max<float>(1.0f, static_cast<float>(rc.bottom - rc.top));
        lx = static_cast<float>(pt.x) * (kCanvasLogicalW / physW);
        ly = static_cast<float>(pt.y) * (kCanvasLogicalH / physH);
        return true;
    }

    bool isCursorOnSlit(float lx, float ly) {
        float cx = kCanvasLogicalW * 0.5f;
        float halfW = std::max(1.0f, g_app.width.value) * 0.5f + 10.0f;
        return (lx >= cx - halfW && lx <= cx + halfW && ly >= 0.0f && ly <= 9.0f);
    }

    bool isCursorInIdleFootprint(float lx, float ly) {
        float cx = kCanvasLogicalW * 0.5f;
        float halfW = idleWidthTarget() * 0.5f + 16.0f;
        return (lx >= cx - halfW && lx <= cx + halfW && ly >= 0.0f && ly <= 48.0f);
    }

    bool isCursorInsideNotch(float lx, float ly) {
        if (shouldBeHidden() || g_app.mode == NotchMode::Hidden) return false;
        float cx = kCanvasLogicalW * 0.5f;
        float halfW = std::max(1.0f, g_app.width.value) * 0.5f + std::max(0.0f, g_app.earRadius.value);
        float hitH = std::max(g_app.height.value, 10.0f) + g_app.offsetY.value;
        return (lx >= cx - halfW && lx <= cx + halfW && ly >= 0.0f && ly <= hitH);
    }

    void pollCursorInteraction() {
        if (g_app.isScrubbing || g_app.isSwipingTab || g_app.draggingMixerRow >= 0) {
            updateClickThrough(false);
            return;
        }

        if (shouldBeHidden()) {
            g_app.hoveredButton = MediaButton::None;
            updateClickThrough(true);
            return;
        }

        float lx = 0.0f, ly = 0.0f;
        if (!getCursorLogicalPos(lx, ly)) {
            updateClickThrough(true);
            return;
        }

        if (g_app.renderer.hitTestChikooBubble(lx, ly, currentVisualState())) {
            updateClickThrough(false);
            return;
        }

        if (g_app.mode == NotchMode::VolumeHud ||
            g_app.mode == NotchMode::BatteryHud ||
            g_app.mode == NotchMode::DeviceHud) {
            bool inside = isCursorInsideNotch(lx, ly);
            updateClickThrough(!inside);
            return;
        }

        if (g_app.mode == NotchMode::Idle) {
            bool inside = isCursorInsideNotch(lx, ly);
            if (inside) {
                if (useHoverSlitOnMaximized()) {
                    setNotchMode(NotchMode::Slit);
                    updateClickThrough(!isCursorOnSlit(lx, ly));
                } else {
                    updateClickThrough(false);
                    setNotchMode(NotchMode::Peek);
                }
            } else {
                updateClickThrough(true);
            }
            return;
        }

        if (g_app.mode == NotchMode::Slit) {
            bool onSlit = isCursorOnSlit(lx, ly);
            bool inFootprint = isCursorInIdleFootprint(lx, ly);
            updateClickThrough(!onSlit);

            if (!onSlit && !inFootprint) {
                setNotchMode(NotchMode::Idle);
            }
            return;
        }

        bool inside = isCursorInsideNotch(lx, ly);
        updateClickThrough(!inside);

        if (inside) {
            MediaButton btn = g_app.renderer.hitTestMediaButton(lx, ly, currentVisualState());
            if (btn != g_app.hoveredButton) {
                g_app.hoveredButton = btn;
                g_app.isAnimating = true;
            }
        } else {
            if (g_app.hoveredButton != MediaButton::None) {
                g_app.hoveredButton = MediaButton::None;
                g_app.isAnimating = true;
            }
            setNotchMode(NotchMode::Idle);
        }
    }

    LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        if (msg == g_app.msgTaskbarCreated && g_app.msgTaskbarCreated != 0) {
            g_app.tray.create(hwnd);
            syncTaskbarStyle(true);
            return 0;
        }

        switch (msg) {
        case WM_SETTINGS_CHANGED:
            applySettingsLive();
            return 0;

        case WM_CHIKOO_RESET_REQ:
            g_app.chikoo.resetStats();
            g_app.isAnimating = true;
            return 0;

        case WM_CLIPBOARDUPDATE:
            if (g_app.settings.enableClipboardHistory && g_app.clipboard.onClipboardUpdate()) {
                g_app.isAnimating = true;
            }
            return 0;

        case WM_CALENDAR_UPDATED:
            applyModeTargets(g_app.mode);
            g_app.isAnimating = true;
            return 0;

        case WM_AMBIENT_LOCK_TRIGGER:
            g_app.ambientLock.activate();
            g_app.isAnimating = true;
            return 0;

        case WM_DESKTOP_MEDIA_CMD:
        case WM_LOCK_MEDIA_CMD:
            if (wParam == 0)      g_app.mediaCtrl.sendCommand(MediaCommandType::Previous);
            else if (wParam == 1) g_app.mediaCtrl.sendCommand(MediaCommandType::TogglePlayPause);
            else if (wParam == 2) g_app.mediaCtrl.sendCommand(MediaCommandType::Next);
            return 0;

        case WM_LYRICS_UPDATED:
            g_app.isAnimating = true;
            return 0;

        case WM_HOTKEY:
            if (wParam == kHotkeyAmbientLock) {
                if (g_app.ambientLock.isActive()) g_app.ambientLock.dismiss();
                else g_app.ambientLock.activate();
                g_app.isAnimating = true;
            }
            return 0;

        case WM_DPICHANGED: {
            UINT newDpiInt = HIWORD(wParam);
            float dpiOverride = (newDpiInt >= 48) ? static_cast<float>(newDpiInt) : 0.0f;
            repositionToMonitor(g_app.settings.monitorIndex, dpiOverride);
            if (g_app.settings.taskbarMode != 0) {
                syncTaskbarStyle(true);
            }
            return 0;
        }

        case WM_DISPLAYCHANGE:
            repositionToMonitor(g_app.settings.monitorIndex);
            if (g_app.settings.taskbarMode != 0) {
                syncTaskbarStyle(true);
            }
            return 0;

        case WM_NCHITTEST:
            return g_app.isClickThrough ? HTTRANSPARENT : HTCLIENT;

        case WM_DEVICECHANGE: {
            if ((wParam == DBT_DEVICEARRIVAL || wParam == DBT_DEVICEREMOVECOMPLETE) && lParam != 0) {
                auto* hdr = reinterpret_cast<const DEV_BROADCAST_HDR*>(lParam);
                if (hdr->dbch_devicetype == DBT_DEVTYP_DEVICEINTERFACE) {
                    auto* dev = reinterpret_cast<const DEV_BROADCAST_DEVICEINTERFACE_W*>(lParam);
                    std::wstring name = resolveUsbFriendlyName(dev->dbcc_name);
                    bool connected = (wParam == DBT_DEVICEARRIVAL);

                    uint64_t now = GetTickCount64();
                    if (name != g_app.lastUsbDeviceName ||
                        connected != g_app.lastUsbConnected ||
                        (now - g_app.lastUsbEventTickMs) > 1500) {
                        g_app.lastUsbDeviceName = name;
                        g_app.lastUsbConnected = connected;
                        g_app.lastUsbEventTickMs = now;

                        triggerBluetoothToast(name, connected ? L"Connected" : L"Disconnected", connected);
                    }
                }
            }
            return TRUE;
        }

        case WM_BT_UPDATED: {
            g_app.btStatus = g_app.btMonitor.getSnapshot();
            if (g_app.btStatus.eventSeq != g_app.lastHandledBtSeq) {
                g_app.lastHandledBtSeq = g_app.btStatus.eventSeq;
                switch (g_app.btStatus.lastEvent) {
                case BtEventKind::RadioOn:
                    triggerBluetoothToast(L"Bluetooth", L"On", true);
                    break;
                case BtEventKind::RadioOff:
                    triggerBluetoothToast(L"Bluetooth", L"Off", false);
                    break;
                case BtEventKind::DeviceConnected: {
                    std::wstring st = (g_app.btStatus.lastEventBattery >= 0)
                        ? (std::to_wstring(g_app.btStatus.lastEventBattery) + L"%")
                        : L"Connected";
                    triggerBluetoothToast(g_app.btStatus.lastDeviceName, st, true);
                    break;
                }
                case BtEventKind::DeviceDisconnected:
                    triggerBluetoothToast(g_app.btStatus.lastDeviceName, L"Disconnected", false);
                    break;
                default:
                    break;
                }
            }
            applyModeTargets(g_app.mode);
            g_app.isAnimating = true;
            return 0;
        }

        case WM_INPUT:
            if (g_app.settings.enableChikoo && g_app.chikoo.handleRawInput(lParam)) {
                g_app.keycapPress.snap(1.0f);
                g_app.keycapPress.target = 0.0f;
                updateChikooBubbleTarget();
                g_app.isAnimating = true;
            }
            return 0;

        case WM_MEDIA_UPDATED:
            g_app.media = g_app.mediaCtrl.getSnapshot();
            g_app.renderer.updateAlbumArt(g_app.media.artBytes, g_app.media.artVersion);
            g_app.desktopLayer.updateAlbumArt(g_app.media.artBytes, g_app.media.artVersion);
            g_app.ambientLock.updateAlbumArt(g_app.media.artBytes, g_app.media.artVersion);
            if (g_app.media.hasMedia) {
                g_app.lyricsSvc.requestTrack(g_app.media.title, g_app.media.artist, g_app.media.durationMs);
            } else {
                g_app.lyricsSvc.clear();
            }
            applyModeTargets(g_app.mode);
            if (g_app.settings.taskbarMode != 0) {
                syncTaskbarStyle();
            }
            return 0;

        case WM_WEATHER_UPDATED:
            g_app.weather = g_app.weatherSvc.getSnapshot();
            applyModeTargets(g_app.mode);
            return 0;

        case WM_VOLUME_UPDATED:
            triggerVolumeHud();
            return 0;

        case WM_AUDIO_DEVICE_CHANGED:
            g_app.volumeMon.rebindDefaultDevice();
            if (g_app.activeTab == 2 && g_app.settings.enableMixer) {
                g_app.appMixer.refresh();
            }
            if (!checkAudioDevice(true)) {
                triggerVolumeHud();
            }
            if (shouldRunBeatDetector()) {
                g_app.beatDetector.requestRebind();
            }
            return 0;

        case WM_POWERBROADCAST:
            if (wParam == PBT_APMPOWERSTATUSCHANGE) {
                checkBatteryStatus();
            }
            return TRUE;

        case WM_MOUSEHWHEEL: {
            if (g_app.settings.swipeTabs && g_app.mode == NotchMode::Expanded) {
                short delta = GET_WHEEL_DELTA_WPARAM(wParam);
                if (delta > 0) setActiveTab(g_app.activeTab + 1);
                else if (delta < 0) setActiveTab(g_app.activeTab - 1);
            }
            return 0;
        }

        case WM_MOUSEWHEEL: {
            short wheelDelta = GET_WHEEL_DELTA_WPARAM(wParam);
            if (wheelDelta != 0) {
                if (g_app.settings.swipeTabs &&
                    (GetKeyState(VK_SHIFT) & 0x8000) &&
                    g_app.mode == NotchMode::Expanded) {
                    if (wheelDelta < 0) setActiveTab(g_app.activeTab + 1);
                    else setActiveTab(g_app.activeTab - 1);
                } else if (g_app.settings.scrollVolume) {
                    g_app.volumeMon.adjustVolume(wheelDelta > 0 ? 0.04f : -0.04f);
                }
            }
            return 0;
        }

        case WM_MOUSEMOVE: {
            if (g_app.draggingMixerRow >= 0) {
                float lx = 0.0f, ly = 0.0f, vol = 0.0f;
                int row = -1;
                bool isMute = false;
                if (getCursorLogicalPos(lx, ly) &&
                    g_app.renderer.hitTestMixerRow(lx, ly, currentVisualState(), row, isMute, vol)) {
                    const auto& sessions = g_app.appMixer.getSessions();
                    if (g_app.draggingMixerRow < static_cast<int>(sessions.size())) {
                        g_app.appMixer.setAppVolume(sessions[g_app.draggingMixerRow].appName, vol);
                        g_app.isAnimating = true;
                    }
                }
                return 0;
            }

            if (g_app.isSwipingTab) {
                float lx = 0.0f, ly = 0.0f;
                if (getCursorLogicalPos(lx, ly)) {
                    float dx = lx - g_app.swipeStartX;
                    if (std::fabs(dx) > 8.0f) g_app.swipeMoved = true;
                    float nextSlide = clampSafe(
                        g_app.swipeStartTab - dx / std::max(1.0f, g_app.width.value), 0.0f, 6.0f);
                    g_app.tabSlide.snap(nextSlide);
                    g_app.isAnimating = true;
                }
                return 0;
            }

            if (g_app.isScrubbing) {
                float lx = 0.0f, ly = 0.0f, progress = 0.0f;
                if (getCursorLogicalPos(lx, ly) &&
                    g_app.renderer.hitTestSeekBar(lx, ly, currentVisualState(), progress)) {
                    g_app.scrubTargetMs = static_cast<int64_t>(progress * static_cast<float>(g_app.media.durationMs));
                    g_app.isAnimating = true;
                }
                return 0;
            }

            pollCursorInteraction();
            return 0;
        }

        case WM_TIMER:
            if (wParam == kHoverTimerId) {
                pollCursorInteraction();
            } else if (wParam == kWindowStateTimerId) {
                bool fs = isFullscreenAppActive(g_app.hMonitor, hwnd);
                bool maxOrTop = !fs && isMaximizedOrTopOverlapActive(g_app.hMonitor, hwnd);

                int notchIdx = resolveLayerMonitorIndex(-1);
                int bgIdx    = resolveLayerMonitorIndex(g_app.settings.beatGlowMonitorIndex);
                int dlIdx    = resolveLayerMonitorIndex(g_app.settings.desktopMonitorIndex);

                bool fsBg = (bgIdx == notchIdx)
                    ? fs
                    : (!g_app.monitors.empty() && isFullscreenAppActive(g_app.monitors[bgIdx].handle, hwnd));
                bool fsDl = (dlIdx == notchIdx)
                    ? fs
                    : (!g_app.monitors.empty() && isFullscreenAppActive(g_app.monitors[dlIdx].handle, hwnd));

                if (fsBg != g_app.fullscreenBeatGlow || fsDl != g_app.fullscreenDesktop) {
                    g_app.fullscreenBeatGlow = fsBg;
                    g_app.fullscreenDesktop  = fsDl;
                    g_app.isAnimating = true;
                }

                if (fs != g_app.fullscreenDetected || maxOrTop != g_app.maximizedDetected) {
                    g_app.fullscreenDetected = fs;
                    g_app.maximizedDetected = maxOrTop;
                    syncVisibilityState();
                }

                if (g_app.settings.ambientLockIdleMinutes > 0 &&
                    !g_app.ambientLock.isActive() &&
                    !g_app.fullscreenDetected) {
                    LASTINPUTINFO lii = { sizeof(lii) };
                    if (GetLastInputInfo(&lii)) {
                        uint32_t idleMs = static_cast<uint32_t>(GetTickCount() - lii.dwTime);
                        uint32_t limitMs = static_cast<uint32_t>(g_app.settings.ambientLockIdleMinutes) * 60000u;
                        if (idleMs >= limitMs) {
                            g_app.ambientLock.activate();
                            g_app.isAnimating = true;
                        }
                    }
                }

                if (g_app.settings.taskbarMode != 0) {
                    syncTaskbarStyle();
                }

                if (g_app.settings.enableChikoo && g_app.chikoo.tick()) {
                    updateChikooBubbleTarget();
                    g_app.isAnimating = true;
                }

                if (g_app.pomodoro.tick()) {
                    std::wstring pTitle, pStatus;
                    if (g_app.pomodoro.consumeCompletionToast(pTitle, pStatus)) {
                        triggerBluetoothToast(pTitle, pStatus, true);
                    }
                    applyModeTargets(g_app.mode);
                    g_app.isAnimating = true;
                }

                if (g_app.settings.enableCalendar && ++g_app.calendarPollTick >= 5) {
                    g_app.calendarPollTick = 0;
                    if (g_app.calendarSvc.tick()) {
                        std::wstring cTitle, cStatus;
                        if (g_app.calendarSvc.consumeReminderToast(cTitle, cStatus)) {
                            triggerBluetoothToast(cTitle, cStatus, true);
                        }
                        applyModeTargets(g_app.mode);
                        g_app.isAnimating = true;
                    }
                }

                if (++g_app.audioPollTick >= 3) {
                    g_app.audioPollTick = 0;
                    checkPrivacyStatus();
                    checkAudioDevice(false);
                }

                if (g_app.settings.enableMixer &&
                    g_app.mode == NotchMode::Expanded &&
                    g_app.activeTab == 2 &&
                    g_app.draggingMixerRow < 0) {
                    if (++g_app.mixerPollTick >= 5) {
                        g_app.mixerPollTick = 0;
                        g_app.appMixer.refresh();
                        g_app.isAnimating = true;
                    }
                }

                if (++g_app.batteryPollTick >= 15) {
                    g_app.batteryPollTick = 0;
                    checkBatteryStatus();
                }

                if ((g_app.settings.beatGlowMode != 0 &&
                     (g_app.beatDetector.getEnergy() > 0.008f || g_app.beatGlow.isVisible())) ||
                    (g_app.media.hasMedia && (g_app.settings.desktopMode != 0 || g_app.settings.desktopLiveLyricsMode)) ||
                    g_app.settings.clockDesktopEnabled ||
                    g_app.settings.telemetryDesktopEnabled ||
                    g_app.desktopLayer.isVisible() ||
                    g_app.ambientLock.isActive()) {
                    g_app.isAnimating = true;
                }
            } else if (wParam == kVolumeHudTimerId) {
                dismissVolumeHud();
            } else if (wParam == kBatteryHudTimerId) {
                dismissBatteryHud();
            } else if (wParam == kDeviceHudTimerId) {
                dismissDeviceHud();
            }
            return 0;

        case WM_LBUTTONDOWN: {
            RECT clientRc = {};
            GetClientRect(hwnd, &clientRc);
            float physW = std::max<float>(1.0f, static_cast<float>(clientRc.right - clientRc.left));
            float physH = std::max<float>(1.0f, static_cast<float>(clientRc.bottom - clientRc.top));
            float lx = static_cast<float>(static_cast<short>(LOWORD(lParam))) * (kCanvasLogicalW / physW);
            float ly = static_cast<float>(static_cast<short>(HIWORD(lParam))) * (kCanvasLogicalH / physH);
            bool hasCursor = true;
            auto state = currentVisualState();

            if (hasCursor && g_app.renderer.hitTestChikooBubble(lx, ly, state)) {
                setActiveTab(3);
                setNotchMode(NotchMode::Expanded);
                return 0;
            }

            if (g_app.mode == NotchMode::VolumeHud) {
                g_app.volumeMon.toggleMute();
                return 0;
            }
            if (g_app.mode == NotchMode::BatteryHud) {
                dismissBatteryHud();
                return 0;
            }
            if (g_app.mode == NotchMode::DeviceHud) {
                dismissDeviceHud();
                return 0;
            }

            if (hasCursor) {
                if (g_app.mode == NotchMode::Expanded) {
                    if (g_app.renderer.hitTestSettingsGear(lx, ly, state)) {
                        PostMessageW(hwnd, WM_COMMAND, IDM_OPEN_SETTINGS, 0);
                        return 0;
                    }

                    int clickedTab = g_app.renderer.hitTestTabBar(lx, ly, state);
                    if (clickedTab >= 0) {
                        setActiveTab(clickedTab);
                        return 0;
                    }

                    if (g_app.renderer.hitTestChikooReset(lx, ly, state)) {
                        g_app.chikoo.resetStats();
                        g_app.isAnimating = true;
                        return 0;
                    }

                    PomodoroButton pBtn = g_app.renderer.hitTestPomodoroButton(lx, ly, state);
                    if (pBtn != PomodoroButton::None) {
                        switch (pBtn) {
                        case PomodoroButton::StartPause: g_app.pomodoro.toggleStartPause(); break;
                        case PomodoroButton::Reset:      g_app.pomodoro.reset(); break;
                        case PomodoroButton::Skip:       g_app.pomodoro.skipPhase(); break;
                        case PomodoroButton::Preset:     g_app.pomodoro.cyclePreset(); break;
                        case PomodoroButton::ToggleMode: g_app.pomodoro.toggleCustomMode(); break;
                        case PomodoroButton::Minus5:     g_app.pomodoro.adjustCustomMinutes(-5); break;
                        case PomodoroButton::Minus1:     g_app.pomodoro.adjustCustomMinutes(-1); break;
                        case PomodoroButton::Plus1:      g_app.pomodoro.adjustCustomMinutes(1); break;
                        case PomodoroButton::Plus5:      g_app.pomodoro.adjustCustomMinutes(5); break;
                        default: break;
                        }
                        applyModeTargets(g_app.mode);
                        g_app.isAnimating = true;
                        return 0;
                    }

                    if (g_app.settings.enableClipboardHistory) {
                        int clipRow = -1;
                        ClipboardAction cAct = g_app.renderer.hitTestClipboard(lx, ly, state, clipRow);
                        if (cAct != ClipboardAction::None) {
                            if (cAct == ClipboardAction::ClearUnpinned) {
                                g_app.clipboard.clearUnpinned();
                            } else if (clipRow >= 0) {
                                size_t idx = static_cast<size_t>(clipRow);
                                if (cAct == ClipboardAction::CopyItem) {
                                    if (g_app.clipboard.copyItemToClipboard(idx)) {
                                        triggerBluetoothToast(L"Clipboard", L"Copied", true);
                                    }
                                } else if (cAct == ClipboardAction::PinItem) {
                                    g_app.clipboard.togglePin(idx);
                                } else if (cAct == ClipboardAction::DeleteItem) {
                                    g_app.clipboard.removeItem(idx);
                                }
                            }
                            g_app.isAnimating = true;
                            return 0;
                        }
                    }

                    if (g_app.settings.enableCalendar) {
                        int calRow = -1;
                        CalendarAction calAct = g_app.renderer.hitTestCalendar(lx, ly, state, calRow);
                        if (calAct == CalendarAction::OpenFolder) {
                            g_app.calendarSvc.openCalendarFolder();
                            return 0;
                        } else if (calAct == CalendarAction::GoogleSignIn) {
                            g_app.calendarSvc.startGoogleSignIn();
                            g_app.isAnimating = true;
                            return 0;
                        } else if (calAct == CalendarAction::GoogleSignOut) {
                            g_app.calendarSvc.signOutGoogle();
                            applyModeTargets(g_app.mode);
                            g_app.isAnimating = true;
                            return 0;
                        } else if (calAct == CalendarAction::SyncNow) {
                            g_app.calendarSvc.triggerGoogleSync();
                            g_app.isAnimating = true;
                            return 0;
                        } else if (calAct == CalendarAction::JoinMeeting && calRow >= 0 &&
                                   calRow < static_cast<int>(state.calendar.upcomingEvents.size())) {
                            const auto& url = state.calendar.upcomingEvents[calRow].joinUrl;
                            if (!url.empty()) {
                                ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                            }
                            return 0;
                        }
                    }

                    if (g_app.settings.enableMixer) {
                        int mixerRow = -1;
                        bool isMuteBtn = false;
                        float mixerVol = 0.0f;
                        if (g_app.renderer.hitTestMixerRow(lx, ly, state, mixerRow, isMuteBtn, mixerVol)) {
                            const auto& sessions = g_app.appMixer.getSessions();
                            if (mixerRow >= 0 && mixerRow < static_cast<int>(sessions.size())) {
                                if (isMuteBtn) {
                                    g_app.appMixer.toggleAppMute(sessions[mixerRow].appName);
                                } else {
                                    g_app.draggingMixerRow = mixerRow;
                                    g_app.appMixer.setAppVolume(sessions[mixerRow].appName, mixerVol);
                                    SetCapture(hwnd);
                                }
                                g_app.isAnimating = true;
                                return 0;
                            }
                        }
                    }
                }

                float progress = 0.0f;
                if (g_app.renderer.hitTestSeekBar(lx, ly, state, progress)) {
                    g_app.isScrubbing = true;
                    g_app.scrubTargetMs = static_cast<int64_t>(progress * static_cast<float>(g_app.media.durationMs));
                    SetCapture(hwnd);
                    g_app.isAnimating = true;
                    return 0;
                }

                MediaButton btn = g_app.renderer.hitTestMediaButton(lx, ly, state);
                if (btn == MediaButton::SwitchSession) {
                    g_app.mediaCtrl.cycleSession();
                    return 0;
                }
                if (btn == MediaButton::Previous) {
                    g_app.mediaCtrl.sendCommand(MediaCommandType::Previous);
                    return 0;
                }
                if (btn == MediaButton::PlayPause) {
                    g_app.mediaCtrl.sendCommand(MediaCommandType::TogglePlayPause);
                    return 0;
                }
                if (btn == MediaButton::Next) {
                    g_app.mediaCtrl.sendCommand(MediaCommandType::Next);
                    return 0;
                }

                if (g_app.mode == NotchMode::Expanded) {
                    if (g_app.settings.swipeTabs) {
                        g_app.isSwipingTab = true;
                        g_app.swipeStartX = lx;
                        g_app.swipeStartTab = g_app.tabSlide.value;
                        g_app.swipeMoved = false;
                        SetCapture(hwnd);
                    } else {
                        setNotchMode(NotchMode::Peek);
                    }
                    return 0;
                }
            }

            if (g_app.mode == NotchMode::Slit) {
                setNotchMode(NotchMode::Peek);
            } else if (g_app.mode == NotchMode::Peek) {
                setNotchMode(NotchMode::Expanded);
            } else if (g_app.mode == NotchMode::Idle) {
                setNotchMode(NotchMode::Expanded);
            }
            return 0;
        }

        case WM_LBUTTONUP:
            if (g_app.draggingMixerRow >= 0) {
                g_app.draggingMixerRow = -1;
                ReleaseCapture();
                g_app.isAnimating = true;
                return 0;
            }
            if (g_app.isSwipingTab) {
                g_app.isSwipingTab = false;
                ReleaseCapture();
                if (!g_app.swipeMoved) {
                    setNotchMode(NotchMode::Peek);
                } else {
                    setActiveTab(static_cast<int>(std::round(g_app.tabSlide.value)));
                }
                return 0;
            }
            if (g_app.isScrubbing) {
                g_app.isScrubbing = false;
                ReleaseCapture();
                g_app.media.positionMs = g_app.scrubTargetMs;
                g_app.media.positionUpdatedTickMs = GetTickCount64();
                g_app.mediaCtrl.seekToMs(g_app.scrubTargetMs);
                g_app.isAnimating = true;
                return 0;
            }
            return 0;

        case WM_CAPTURECHANGED:
            g_app.isScrubbing = false;
            g_app.draggingMixerRow = -1;
            if (g_app.isSwipingTab) {
                g_app.isSwipingTab = false;
                setActiveTab(static_cast<int>(std::round(g_app.tabSlide.value)));
            }
            return 0;

        case WM_RBUTTONUP:
            g_app.tray.showContextMenu(hwnd, g_app.autoHideFullscreen, g_app.slimOnMaximized, g_app.manuallyHidden);
            return 0;

        case WM_TRAYICON:
            if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
                g_app.tray.showContextMenu(hwnd, g_app.autoHideFullscreen, g_app.slimOnMaximized, g_app.manuallyHidden);
            } else if (lParam == WM_LBUTTONDBLCLK) {
                g_app.manuallyHidden = !g_app.manuallyHidden;
                syncVisibilityState();
            }
            return 0;

        case WM_COMMAND:
            switch (LOWORD(wParam)) {
            case IDM_OPEN_SETTINGS:
                g_app.settingsWin.open(g_app.hInstance, hwnd, &g_app.settings, g_app.monitors);
                break;
            case IDM_TOGGLE_AUTOHIDE:
                g_app.autoHideFullscreen = !g_app.autoHideFullscreen;
                g_app.settings.autoHideFullscreen = g_app.autoHideFullscreen;
                SettingsStore::save(g_app.settings);
                syncVisibilityState();
                break;
            case IDM_TOGGLE_SLIM:
                g_app.slimOnMaximized = !g_app.slimOnMaximized;
                g_app.settings.slimOnMaximized = g_app.slimOnMaximized;
                SettingsStore::save(g_app.settings);
                syncVisibilityState();
                break;
            case IDM_TOGGLE_HIDE:
                g_app.manuallyHidden = !g_app.manuallyHidden;
                syncVisibilityState();
                break;
            case IDM_EXIT:
                DestroyWindow(hwnd);
                break;
            }
            return 0;

        case WM_UPDATE_CHECK_DONE: {
            auto up = g_app.updater.getSnapshot();
            if (up.updateAvailable) {
                triggerBluetoothToast(L"Update Available", L"v" + up.latestVersion, true);
            } else if (wParam != 0) {
                if (!up.errorText.empty()) {
                    triggerBluetoothToast(L"Update Check", up.errorText, false);
                } else {
                    triggerBluetoothToast(L"Viz-Notch", L"Up to Date", true);
                }
            }
            return 0;
        }

        case WM_UPDATE_ACTION_REQ: {
            auto up = g_app.updater.getSnapshot();
            if (up.isDownloading) {
                triggerBluetoothToast(L"Viz-Notch", L"Downloading...", true);
            } else if (up.updateAvailable) {
                triggerBluetoothToast(L"Updating to v" + up.latestVersion, L"Downloading...", true);
                g_app.updater.downloadAndInstallAsync();
            } else {
                triggerBluetoothToast(L"Viz-Notch", L"Checking...", true);
                g_app.updater.checkAsync(true);
            }
            return 0;
        }

        case WM_UPDATE_INSTALL_STATUS: {
            if (wParam != 0) {
                // Exit cleanly so Local\VizNotchSingleInstanceMutex releases immediately
                DestroyWindow(hwnd);
            } else {
                auto up = g_app.updater.getSnapshot();
                triggerBluetoothToast(
                    L"Update Failed",
                    up.errorText.empty() ? L"Try again" : up.errorText,
                    false);
            }
            return 0;
        }

        case WM_DESTROY:
            UnregisterHotKey(hwnd, kHotkeyAmbientLock);
            if (g_app.usbNotifyHandle) {
                UnregisterDeviceNotification(g_app.usbNotifyHandle);
                g_app.usbNotifyHandle = nullptr;
            }
            g_app.settingsWin.close();
            g_app.updater.shutdown();
            g_app.calendarSvc.shutdown();
            g_app.clipboard.shutdown();
            g_app.chikoo.shutdown();
            g_app.weatherSvc.stop();
            g_app.lyricsSvc.stop();
            g_app.telemetryMon.stop();
            g_app.appMixer.shutdown();
            g_app.audioStatusMon.shutdown();
            g_app.volumeMon.shutdown();
            g_app.mediaCtrl.stop();
            g_app.tray.remove();
            g_app.taskbarStyler.restore();
            g_app.beatDetector.stop();
            g_app.beatGlow.shutdown();
            g_app.desktopLayer.shutdown();
            g_app.ambientLock.shutdown();
            g_app.btMonitor.stop();
            PostQuitMessage(0);
            return 0;
        }

        return DefWindowProc(hwnd, msg, wParam, lParam);
    }
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    HANDLE hSingleInstance = CreateMutexW(nullptr, FALSE, L"Local\\VizNotchSingleInstanceMutex");
    if (hSingleInstance && GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(hSingleInstance);
        return 0;
    }

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    initDisplayPacer();

    g_app.hInstance = hInstance;
    g_app.settings = SettingsStore::load();
    g_app.lastWeatherCity    = g_app.settings.weatherCity;
    g_app.autoHideFullscreen = g_app.settings.autoHideFullscreen;
    g_app.slimOnMaximized    = g_app.settings.slimOnMaximized;

    const wchar_t* kClassName = L"VizNotchOverlayClass";
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);

    POINT origin = { 0, 0 };
    g_app.hMonitor = MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(g_app.hMonitor, &mi);

    float sysDpi = static_cast<float>(GetDpiForSystem());
    if (sysDpi < 48.0f) sysDpi = 96.0f;
    g_app.dpi = getMonitorDpi(g_app.hMonitor, sysDpi);

    int physW = static_cast<int>(std::round(kCanvasLogicalW * g_app.dpi / 96.0f));
    int physH = static_cast<int>(std::round(kCanvasLogicalH * g_app.dpi / 96.0f));
    int monW = mi.rcMonitor.right - mi.rcMonitor.left;

    g_app.winLeft = mi.rcMonitor.left + (monW - physW) / 2;
    g_app.winTop = mi.rcMonitor.top;

    DWORD exStyle = WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP |
                    WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TRANSPARENT;

    g_app.hwnd = CreateWindowExW(
        exStyle, kClassName, L"Viz-Notch", WS_POPUP,
        g_app.winLeft, g_app.winTop, physW, physH,
        nullptr, nullptr, hInstance, nullptr);

    if (!g_app.hwnd) {
        CoUninitialize();
        if (hSingleInstance) CloseHandle(hSingleInstance);
        return -1;
    }
    if (!g_app.renderer.initialize(g_app.hwnd, physW, physH, g_app.dpi)) {
        CoUninitialize();
        if (hSingleInstance) CloseHandle(hSingleInstance);
        return -1;
    }

    repositionToMonitor(g_app.settings.monitorIndex);

    DEV_BROADCAST_DEVICEINTERFACE_W usbFilter = {};
    usbFilter.dbcc_size = sizeof(usbFilter);
    usbFilter.dbcc_devicetype = DBT_DEVTYP_DEVICEINTERFACE;
    usbFilter.dbcc_classguid = kGuidDevinterfaceUsbDevice;
    g_app.usbNotifyHandle = RegisterDeviceNotificationW(
        g_app.hwnd, &usbFilter, DEVICE_NOTIFY_WINDOW_HANDLE);

    g_app.msgTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    g_app.tray.create(g_app.hwnd);
    g_app.mediaCtrl.start(g_app.hwnd);
    g_app.lyricsSvc.start(g_app.hwnd);

    if (g_app.volumeMon.initialize(g_app.hwnd)) {
        g_app.volume = g_app.volumeMon.getSnapshot();
        g_app.volumeDisplayPct.snap(g_app.volume.muted ? 0.0f : g_app.volume.level * 100.0f);
    }

    g_app.batteryMon.poll();
    g_app.battery = g_app.batteryMon.getSnapshot();
    if (g_app.battery.hasBattery) {
        g_app.batteryDisplayPct.snap(static_cast<float>(g_app.battery.percent));
    }
    updatePowerSaverState();

    if (g_app.audioStatusMon.initialize()) {
        g_app.audioStatus = g_app.audioStatusMon.getSnapshot();
        g_app.lastAudioDeviceName = g_app.audioStatus.deviceName;
    }

    g_app.appMixer.initialize();
    g_app.weatherSvc.setManualCity(g_app.settings.weatherCity);
    if (g_app.settings.enableWeather) {
        g_app.weatherSvc.start(g_app.hwnd);
    } else {
        g_app.weather.isLoading = false;
    }
    if (g_app.settings.enableChikoo) {
        g_app.chikoo.initialize(g_app.hwnd);
    }
    if (g_app.settings.enableClipboardHistory) {
        g_app.clipboard.initialize(g_app.hwnd);
    }
    g_app.calendarSvc.setNotifyHwnd(g_app.hwnd);
    if (g_app.settings.enableCalendar) {
        g_app.calendarSvc.tick(true);
    }
    if (g_app.settings.telemetryDesktopEnabled || g_app.settings.ambientLockShowTelemetry) {
        g_app.telemetryMon.start();
    }
    g_app.taskbarStyler.initialize();
    syncTaskbarStyle();

    if (!g_app.monitors.empty()) {
        int bgIdx   = resolveLayerMonitorIndex(g_app.settings.beatGlowMonitorIndex);
        int dlIdx   = resolveLayerMonitorIndex(g_app.settings.desktopMonitorIndex);
        int lockIdx = resolveLayerMonitorIndex(g_app.settings.ambientLockMonitorIndex);

        const auto& bgMon   = g_app.monitors[bgIdx];
        const auto& dlMon   = g_app.monitors[dlIdx];
        const auto& lockMon = g_app.monitors[lockIdx];

        g_app.beatGlow.initialize(hInstance, bgMon.rect);
        g_app.desktopLayer.initialize(hInstance, g_app.hwnd, dlMon.rect, getMonitorDpi(dlMon.handle, g_app.dpi));
        g_app.ambientLock.initialize(hInstance, g_app.hwnd, lockMon.rect, getMonitorDpi(lockMon.handle, g_app.dpi));
    }
    RegisterHotKey(g_app.hwnd, kHotkeyAmbientLock, MOD_CONTROL | MOD_ALT, 'L');

    if (shouldRunBeatDetector() && !(g_app.powerSaverActive && g_app.battery.isCritical)) {
        g_app.beatDetector.start();
    }

    g_app.btMonitor.start(g_app.hwnd);

    g_app.updater.setNotifyHwnd(g_app.hwnd);
    g_app.updater.checkAsync(false);

    ShowWindow(g_app.hwnd, SW_SHOWNOACTIVATE);
    SetTimer(g_app.hwnd, kHoverTimerId, g_app.powerSaverActive ? 33 : 10, nullptr);
    SetTimer(g_app.hwnd, kWindowStateTimerId, 200, nullptr);

    LARGE_INTEGER freq, lastTime;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&lastTime);

    MSG msg = {};
    while (true) {
        bool hideBeatGlow = g_app.manuallyHidden || (g_app.autoHideFullscreen && g_app.fullscreenBeatGlow);
        bool hideDesktop  = g_app.manuallyHidden || (g_app.autoHideFullscreen && g_app.fullscreenDesktop);

        bool keepLiveAnim =
            g_app.isScrubbing ||
            g_app.isSwipingTab ||
            (g_app.draggingMixerRow >= 0) ||
            (g_app.pomodoro.getSnapshot().isRunning && g_app.mode != NotchMode::Hidden) ||
            (g_app.settings.enableChikoo && g_app.chikoo.getSnapshot().isTyping && g_app.mode != NotchMode::Hidden) ||
            (((g_app.settings.enableMicIndicator && g_app.audioStatus.micActive) ||
              (g_app.settings.enableCamIndicator && g_app.audioStatus.camActive)) &&
             g_app.mode != NotchMode::Hidden) ||
            (g_app.batteryHudVisible && g_app.battery.isCharging &&
             g_app.mode != NotchMode::Hidden) ||
            (g_app.media.hasMedia && g_app.media.isPlaying &&
             g_app.mode != NotchMode::Hidden && g_app.mode != NotchMode::Slit) ||
            (g_app.renderer.isMarqueeActive() &&
             (g_app.mode == NotchMode::Peek || g_app.mode == NotchMode::Expanded)) ||
            (g_app.settings.beatGlowMode != 0 &&
             (g_app.beatDetector.getEnergy() > 0.006f || g_app.beatGlow.isVisible())) ||
            (g_app.media.hasMedia && g_app.settings.desktopMode != 0 && !hideDesktop) ||
            (g_app.media.hasMedia && g_app.settings.desktopLiveLyricsMode && !hideDesktop) ||
            (g_app.settings.clockDesktopEnabled && !hideDesktop) ||
            (g_app.settings.telemetryDesktopEnabled && !hideDesktop) ||
            g_app.desktopLayer.isVisible() ||
            g_app.ambientLock.isActive();

        if (g_app.isAnimating || keepLiveAnim) {
            while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                if (msg.message == WM_QUIT) {
                    CoUninitialize();
                    if (hSingleInstance) CloseHandle(hSingleInstance);
                    return 0;
                }
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }

            if (g_app.powerSaverActive && !g_app.isAnimating &&
                !g_app.isScrubbing && !g_app.isSwipingTab && g_app.draggingMixerRow < 0) {
                uint64_t nowMs = GetTickCount64();
                if (nowMs - g_app.lastThrottledRenderMs < 33ULL) {
                    Sleep(12);
                    continue;
                }
                g_app.lastThrottledRenderMs = nowMs;
            }

            pollCursorInteraction();

            LARGE_INTEGER now;
            QueryPerformanceCounter(&now);
            float dt = static_cast<float>(now.QuadPart - lastTime.QuadPart) / static_cast<float>(freq.QuadPart);
            lastTime = now;
            if (dt > 0.05f) dt = 0.05f;
            float nominalDt = 1.0f / std::max(30.0f, g_app.refreshHz);
            if (std::fabs(dt - nominalDt) < nominalDt * 0.25f) {
                dt = dt * 0.35f + nominalDt * 0.65f;
            }
            g_app.animTime += dt;

            if (g_app.settings.enableChikoo && g_app.chikoo.tick()) {
                updateChikooBubbleTarget();
            }

            bool moving = false;
            moving |= g_app.width.update(dt);
            moving |= g_app.height.update(dt);
            moving |= g_app.bottomRadius.update(dt);
            moving |= g_app.earRadius.update(dt);
            moving |= g_app.borderOpacity.update(dt);
            moving |= g_app.offsetY.update(dt);
            moving |= g_app.volumeDisplayPct.update(dt);
            moving |= g_app.volumeHudAlphaPct.update(dt);
            moving |= g_app.batteryDisplayPct.update(dt);
            moving |= g_app.batteryHudAlphaPct.update(dt);
            moving |= g_app.deviceHudAlphaPct.update(dt);
            moving |= g_app.tabSlide.update(dt);
            moving |= g_app.keycapPress.update(dt);
            moving |= g_app.chikooBubblePct.update(dt);

            g_app.renderer.render(currentVisualState());
            g_app.isAnimating = moving;

            BeatAudioFrame audio = g_app.beatDetector.getFrame();

            BeatGlowRenderParams bgp;
            bgp.style        = static_cast<BeatGlowStyle>(clampSafe(g_app.settings.beatGlowMode, 0, 5));
            bgp.reactivity   = beatGlowReactivityScale() * (g_app.powerSaverActive ? 0.65f : 1.0f);
            bgp.thicknessPx  = g_app.settings.beatGlowThickness;
            bgp.opacity      = g_app.settings.beatGlowOpacity;
            bgp.colorTheme   = g_app.settings.beatGlowColorTheme;
            bgp.outlineNotch = g_app.settings.beatGlowOutlineNotch;

            bgp.energy       = audio.energy;
            bgp.bass         = audio.bass;
            bgp.beat         = audio.beat;
            bgp.albumAccent  = g_app.renderer.getAccentColor();
            bgp.hasMedia     = g_app.media.hasMedia;
            bgp.animTime     = g_app.animTime;
            bgp.dt           = dt;
            bgp.forceHide    = hideBeatGlow || (g_app.powerSaverActive && g_app.battery.isCritical);
            bgp.notch        = currentNotchOutline();
            bgp.notchHwnd    = g_app.hwnd;
            g_app.beatGlow.render(bgp);

            DesktopLayerRenderParams dlp;
            dlp.mode                 = static_cast<DesktopMode>(clampSafe(g_app.settings.desktopMode, 0, 6));
            dlp.colorTheme           = g_app.settings.desktopColorTheme;
            dlp.cardStyle            = g_app.settings.desktopCardStyle;
            dlp.position             = g_app.settings.desktopPosition;
            dlp.scale                = g_app.settings.desktopScale;
            dlp.opacity              = g_app.settings.desktopOpacity;
            dlp.ambientBackdrop      = g_app.settings.desktopAmbientBackdrop;
            dlp.audioReactive        = g_app.settings.desktopAudioReactive && !g_app.powerSaverActive;
            dlp.showParticles        = g_app.settings.desktopParticles && !g_app.powerSaverActive;
            dlp.vinylDetails         = g_app.settings.desktopVinylDetails;
            dlp.showTrackInfo        = g_app.settings.desktopShowTrackInfo;
            dlp.hideWhenIdle         = g_app.settings.desktopHideWhenIdle;
            dlp.hasMedia             = g_app.media.hasMedia;
            dlp.isPlaying            = g_app.media.isPlaying;
            dlp.title                = g_app.media.title;
            dlp.artist               = g_app.media.artist;
            dlp.sourceApp            = g_app.media.sourceApp;
            dlp.durationMs           = g_app.media.durationMs;
            dlp.positionMs           = livePlaybackPositionMs();
            dlp.albumAccent          = g_app.renderer.getAccentColor();
            dlp.energy               = audio.energy;
            dlp.bass                 = audio.bass;
            dlp.beat                 = audio.beat;
            dlp.animTime             = g_app.animTime;
            dlp.dt                   = dt;
            dlp.forceHide            = hideDesktop;

            // Phase 3.2 Desktop Clock parameters
            dlp.clockEnabled         = g_app.settings.clockDesktopEnabled;
            dlp.clockStyle           = static_cast<ClockFaceStyle>(clampSafe(g_app.settings.clockFace, 0, 6));
            dlp.clock24Hour          = g_app.settings.clock24Hour;
            dlp.clockShowSeconds     = g_app.settings.clockShowSeconds;
            dlp.clockShowDate        = g_app.settings.clockShowDate;
            dlp.clockPosition        = g_app.settings.clockDesktopPosition;
            dlp.clockScale           = g_app.settings.clockScale;

            // Phase 3.3 Live Lyrics parameters
            dlp.liveLyricsMode       = g_app.settings.desktopLiveLyricsMode;
            dlp.liveLyricsStyle      = static_cast<LiveLyricsStyle>(clampSafe(g_app.settings.liveLyricsStyle, 0, 4));
            dlp.liveLyricsColorTheme = clampSafe(g_app.settings.liveLyricsColorTheme, 0, 7);
            dlp.liveLyricsScale      = g_app.settings.liveLyricsScale;
            dlp.liveLyricsOpacity    = g_app.settings.liveLyricsOpacity;
            dlp.liveLyricsOffsetMs   = g_app.settings.liveLyricsOffsetMs;
            dlp.liveLyricsBackdrop   = g_app.settings.liveLyricsBackdrop;
            dlp.lyrics               = g_app.lyricsSvc.getSnapshot();

            // Phase 3.4 System Telemetry parameters
            dlp.telemetryEnabled     = g_app.settings.telemetryDesktopEnabled;
            dlp.telemetryPosition    = g_app.settings.telemetryDesktopPosition;
            dlp.telemetryScale       = g_app.settings.telemetryScale;
            dlp.telemetry            = g_app.telemetryMon.getSnapshot();
            g_app.desktopLayer.render(dlp);

            // Phase 3.2 & 3.4.7 Lockscreen Desktop Layer render pass
            AmbientLockRenderParams alp;
            alp.clockStyle       = static_cast<ClockFaceStyle>(clampSafe(g_app.settings.clockFace, 0, 6));
            alp.use24Hour        = g_app.settings.clock24Hour;
            alp.showSeconds      = g_app.settings.clockShowSeconds;
            alp.showDate         = g_app.settings.clockShowDate;
            alp.clockScale       = clampSafe(g_app.settings.clockScale * 1.15f, 0.75f, 1.50f);
            alp.burnInShift      = g_app.settings.ambientLockBurnInShift;
            alp.backdropMode     = static_cast<LockBackdropMode>(clampSafe(g_app.settings.ambientLockBackdrop, 0, 3));
            alp.layoutPreset     = static_cast<LockLayoutPreset>(clampSafe(g_app.settings.ambientLockLayout, 0, 2));
            alp.showMedia        = g_app.settings.ambientLockShowMedia;
            alp.showTelemetry    = g_app.settings.ambientLockShowTelemetry;
            alp.interactiveMode  = g_app.settings.ambientLockInteractive;
            alp.colorTheme       = g_app.settings.desktopColorTheme;
            alp.albumAccent      = g_app.renderer.getAccentColor();
            alp.hasMedia         = g_app.media.hasMedia;
            alp.isPlaying        = g_app.media.isPlaying;
            alp.title            = g_app.media.title;
            alp.artist           = g_app.media.artist;
            alp.durationMs       = g_app.media.durationMs;
            alp.positionMs       = livePlaybackPositionMs();
            alp.lyricsStyle      = static_cast<LiveLyricsStyle>(clampSafe(g_app.settings.liveLyricsStyle, 0, 4));
            alp.lyricsColorTheme = clampSafe(g_app.settings.liveLyricsColorTheme, 0, 7);
            alp.lyricsScale      = g_app.settings.liveLyricsScale;
            alp.lyricsOffsetMs   = g_app.settings.liveLyricsOffsetMs;
            alp.lyrics           = g_app.lyricsSvc.getSnapshot();
            alp.telemetry        = g_app.telemetryMon.getSnapshot();
            alp.hasWeather       = g_app.settings.enableWeather && g_app.weather.valid;
            if (alp.hasWeather) {
                int temp = g_app.settings.useFahrenheit
                    ? static_cast<int>(std::round(g_app.weather.currentTempC * 9.0f / 5.0f + 32.0f))
                    : static_cast<int>(std::round(g_app.weather.currentTempC));
                alp.weatherLabel = std::to_wstring(temp) +
                    (g_app.settings.useFahrenheit ? L"\x00B0" L"F" : L"\x00B0" L"C");
                if (!alp.weatherLabel.empty() && !g_app.weather.conditionText.empty()) {
                    alp.weatherLabel += L" " + g_app.weather.conditionText;
                }
            }
            alp.hasBattery       = g_app.battery.hasBattery;
            alp.batteryPercent   = g_app.battery.percent;
            alp.batteryCharging  = g_app.battery.isCharging;
            alp.animTime         = g_app.animTime;
            alp.dt               = dt;
            g_app.ambientLock.render(alp);

            if (!moving && g_app.mode == NotchMode::Hidden && !g_app.isWindowHidden) {
                ShowWindow(g_app.hwnd, SW_HIDE);
                g_app.isWindowHidden = true;
            }

            waitForDisplayVSync();
        } else {
            if (GetMessageW(&msg, nullptr, 0, 0) <= 0) break;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            QueryPerformanceCounter(&lastTime);
        }
    }

    CoUninitialize();
    if (hSingleInstance) CloseHandle(hSingleInstance);
    return 0;
}