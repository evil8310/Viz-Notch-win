#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "settings_window.hpp"
#include "ambient_lock.hpp"
#include "clock_faces.hpp"
#include "live_lyrics.hpp"
#include "resource.h"
#include "updater.hpp"
#include <dwmapi.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <cwctype>

namespace {
    constexpr wchar_t kSettingsClassName[] = L"VizNotchSettingsWindowClass";
    constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;
    constexpr float kSidebarW = 160.0f;
    constexpr float kHeaderH = 62.0f;
    constexpr float kRowH = 52.0f;
    constexpr float kRowGap = 7.0f;

    template <typename T>
    T clampSafe(T val, T lo, T hi) {
        if (hi < lo) return lo;
        return std::clamp(val, lo, hi);
    }

    bool ptInRect(float x, float y, const D2D1_RECT_F& r) {
        return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
    }

    float safeWindowDpi(HWND hwnd) {
        float dpi = hwnd ? static_cast<float>(GetDpiForWindow(hwnd)) : static_cast<float>(GetDpiForSystem());
        return (dpi >= 48.0f) ? dpi : 96.0f;
    }

    void bringSettingsToFront(HWND target) {
        if (!target) return;
        if (IsIconic(target)) {
            ShowWindow(target, SW_RESTORE);
        } else {
            ShowWindow(target, SW_SHOW);
        }
        // Temporarily toggle TOPMOST so Windows surfaces the window even when opened from a WS_EX_NOACTIVATE overlay
        SetWindowPos(target, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
        SetWindowPos(target, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        SetForegroundWindow(target);
        SetActiveWindow(target);
        SetFocus(target);
    }

    std::wstring trimCity(const std::wstring& s) {
        size_t a = 0;
        while (a < s.size() && std::iswspace(s[a])) ++a;
        size_t b = s.size();
        while (b > a && std::iswspace(s[b - 1])) --b;
        return s.substr(a, b - a);
    }

    std::wstring layerMonitorLabel(int pref, const std::vector<MonitorEntry>& monitors) {
        if (pref < 0) return L"Follow Notch";
        if (monitors.empty()) return L"Primary";
        int idx = clampSafe(pref, 0, static_cast<int>(monitors.size()) - 1);
        return monitors[idx].label;
    }

    int nextLayerMonitor(int cur, size_t monitorCount) {
        if (monitorCount == 0) return -1;
        if (cur < 0) return 0;
        int next = cur + 1;
        return (next >= static_cast<int>(monitorCount)) ? -1 : next;
    }

    const wchar_t* tabName(int tab) {
        switch (tab) {
        case 0: return L"Media";
        case 1: return L"Weather";
        case 2: return L"Mixer";
        case 3: return L"Chikoo";
        case 4: return L"Focus";
        case 5: return L"Clips";
        case 6: return L"Cal";
        default: return L"Weather";
        }
    }

    const wchar_t* taskbarModeName(int mode) {
        switch (mode) {
        case 1: return L"Clear";
        case 2: return L"Blur";
        case 3: return L"Album Tint";
        default: return L"Off";
        }
    }

    const wchar_t* batterySaverModeName(int mode) {
        switch (mode) {
        case 1: return L"Auto";
        case 2: return L"On Battery";
        default: return L"Off";
        }
    }

    const wchar_t* beatStyleName(int style) {
        switch (style) {
        case 1: return L"Ambient Pulse";
        case 2: return L"Neon Runner";
        case 3: return L"Liquid Flow";
        case 4: return L"Dual Comet";
        case 5: return L"Prism Wave";
        default: return L"Off";
        }
    }

    const wchar_t* beatReactivityName(int r) {
        switch (r) {
        case 0: return L"Subtle";
        case 1: return L"Medium";
        case 2: return L"Vivid";
        case 3: return L"Overdrive";
        default: return L"Medium";
        }
    }

    const wchar_t* beatColorName(int c) {
        switch (c) {
        case 1: return L"Cyber Neon";
        case 2: return L"Sunset";
        case 3: return L"Emerald";
        case 4: return L"Rainbow";
        default: return L"Album Art";
        }
    }

    const wchar_t* desktopModeName(int m) {
        switch (m) {
        case 1: return L"Turntable";
        case 2: return L"Album Sleeve";
        case 3: return L"Ambient Aura";
        case 4: return L"Event Horizon";
        case 5: return L"Solar Eclipse";
        case 6: return L"Celestial Orrery";
        default: return L"Off";
        }
    }

    const wchar_t* desktopThemeName(int c) {
        switch (c) {
        case 1:  return L"Cosmic Royal";
        case 2:  return L"Cyber Neon";
        case 3:  return L"Sunset";
        case 4:  return L"Emerald";
        case 5:  return L"Monochrome";
        case 6:  return L"Deep Nebula";
        case 7:  return L"Solar Flare";
        case 8:  return L"Event Horizon";
        case 9:  return L"Lunar Eclipse";
        case 10: return L"Supernova";
        case 11: return L"Void & Stardust";
        default: return L"Album Art";
        }
    }

    const wchar_t* desktopCardName(int s) {
        switch (s) {
        case 1: return L"Tinted Glass";
        case 2: return L"Floating";
        default: return L"Frosted Dark";
        }
    }

    const wchar_t* desktopPosName(int p) {
        switch (p) {
        case 1: return L"Bottom-Left";
        case 2: return L"Bottom-Right";
        case 3: return L"Top-Left";
        case 4: return L"Top-Right";
        default: return L"Center";
        }
    }

    const wchar_t* telemetryPosName(int p) {
        switch (p) {
        case 0: return L"Top-Left";
        case 1: return L"Top-Right";
        case 3: return L"Bottom-Right";
        case 4: return L"Top-Center";
        default: return L"Bottom-Left";
        }
    }

    const wchar_t* clockPosName(int p) {
        switch (p) {
        case 1: return L"Center";
        case 2: return L"Bottom-Left";
        case 3: return L"Bottom-Right";
        case 4: return L"Top-Right";
        default: return L"Top-Center";
        }
    }

    const wchar_t* lockTimeoutName(int mins) {
        switch (mins) {
        case 1:  return L"1 Min";
        case 3:  return L"3 Min";
        case 5:  return L"5 Min";
        case 10: return L"10 Min";
        case 15: return L"15 Min";
        default: return L"Off";
        }
    }

    int nextLockTimeout(int cur) {
        switch (cur) {
        case 0:  return 1;
        case 1:  return 3;
        case 3:  return 5;
        case 5:  return 10;
        case 10: return 15;
        default: return 0;
        }
    }
}

void SettingsWindow::open(HINSTANCE hInstance, HWND ownerHwnd, AppSettings* settings,
                          const std::vector<MonitorEntry>& monitors) {
    m_ownerHwnd = ownerHwnd;
    m_settings = settings;
    m_monitors = monitors;

    if (!hInstance) hInstance = GetModuleHandleW(nullptr);

    if (m_hwnd && IsWindow(m_hwnd)) {
        rebuildRows();
        bringSettingsToFront(m_hwnd);
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }

    WNDCLASSEXW existing = {};
    existing.cbSize = sizeof(existing);
    if (!GetClassInfoExW(hInstance, kSettingsClassName, &existing)) {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = sWndProc;
        wc.hInstance = hInstance;
        wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));
        wc.hIconSm = static_cast<HICON>(LoadImageW(
            hInstance,
            MAKEINTRESOURCEW(IDI_APP_ICON),
            IMAGE_ICON,
            GetSystemMetrics(SM_CXSMICON),
            GetSystemMetrics(SM_CYSMICON),
            LR_SHARED));
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        wc.lpszClassName = kSettingsClassName;
        if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
            return;
        }
    }

    float dpi = safeWindowDpi(ownerHwnd);
    int winW = static_cast<int>(std::round(640.0f * dpi / 96.0f));
    int winH = static_cast<int>(std::round(565.0f * dpi / 96.0f));

    RECT workArea = {};
    if (ownerHwnd) {
        HMONITOR hMon = MonitorFromWindow(ownerHwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi = { sizeof(mi) };
        if (GetMonitorInfoW(hMon, &mi)) {
            workArea = mi.rcWork;
        } else {
            SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
        }
    } else {
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    }

    int left = workArea.left + ((workArea.right - workArea.left) - winW) / 2;
    int top  = workArea.top  + ((workArea.bottom - workArea.top) - winH) / 2;

    m_hwnd = CreateWindowExW(
        WS_EX_APPWINDOW, kSettingsClassName, L"Viz-Notch Settings",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        left, top, winW, winH,
        nullptr, nullptr, hInstance, this);

    if (!m_hwnd) return;

    BOOL dark = TRUE;
    DwmSetWindowAttribute(m_hwnd, kDwmwaUseImmersiveDarkMode, &dark, sizeof(dark));

    rebuildRows();
    UpdateWindow(m_hwnd);
    bringSettingsToFront(m_hwnd);
}

void SettingsWindow::refreshMonitors(const std::vector<MonitorEntry>& monitors) {
    m_monitors = monitors;
    if (m_hwnd && IsWindow(m_hwnd)) {
        InvalidateRect(m_hwnd, nullptr, FALSE);
    }
}

void SettingsWindow::close() {
    if (m_hwnd && IsWindow(m_hwnd)) {
        DestroyWindow(m_hwnd);
    }
}

LRESULT CALLBACK SettingsWindow::sWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    SettingsWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<SettingsWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->m_hwnd = hwnd;
    } else {
        self = reinterpret_cast<SettingsWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) return self->handleMessage(msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool SettingsWindow::ensureResources() {
    if (!m_d2dFactory) {
        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, m_d2dFactory.GetAddressOf()))) {
            return false;
        }
    }
    if (!m_dwrite) {
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(m_dwrite.GetAddressOf())))) {
            return false;
        }
        m_dwrite->CreateTextFormat(L"Segoe UI Variable Display", nullptr,
            DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            18.0f, L"en-US", &m_titleFmt);
        m_dwrite->CreateTextFormat(L"Segoe UI Variable Text", nullptr,
            DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            13.0f, L"en-US", &m_labelFmt);
        m_dwrite->CreateTextFormat(L"Segoe UI Variable Text", nullptr,
            DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            11.0f, L"en-US", &m_subFmt);
        m_dwrite->CreateTextFormat(L"Segoe UI Variable Text", nullptr,
            DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
            11.5f, L"en-US", &m_pillFmt);
        m_pillFmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        m_pillFmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    }

    if (!m_rt) {
        RECT rc = {};
        GetClientRect(m_hwnd, &rc);
        D2D1_SIZE_U sz = D2D1::SizeU(
            std::max<UINT>(1, rc.right - rc.left),
            std::max<UINT>(1, rc.bottom - rc.top));

        if (FAILED(m_d2dFactory->CreateHwndRenderTarget(
                D2D1::RenderTargetProperties(),
                D2D1::HwndRenderTargetProperties(m_hwnd, sz), &m_rt))) {
            return false;
        }
        float dpi = safeWindowDpi(m_hwnd);
        m_rt->SetDpi(dpi, dpi);

        m_rt->CreateSolidColorBrush(D2D1::ColorF(0.075f, 0.080f, 0.095f, 1.0f), &m_bgBrush);
        m_rt->CreateSolidColorBrush(D2D1::ColorF(0.130f, 0.138f, 0.162f, 1.0f), &m_cardBrush);
        m_rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.08f), &m_borderBrush);
        m_rt->CreateSolidColorBrush(D2D1::ColorF(0.95f, 0.96f, 0.98f, 1.0f), &m_textBrush);
        m_rt->CreateSolidColorBrush(D2D1::ColorF(0.62f, 0.66f, 0.74f, 1.0f), &m_subBrush);
        m_rt->CreateSolidColorBrush(D2D1::ColorF(0.24f, 0.84f, 0.56f, 1.0f), &m_accentBrush);
    }
    return true;
}

void SettingsWindow::discardResources() {
    m_bgBrush.Reset();
    m_cardBrush.Reset();
    m_borderBrush.Reset();
    m_textBrush.Reset();
    m_subBrush.Reset();
    m_accentBrush.Reset();
    m_rt.Reset();
}

void SettingsWindow::clampScroll() {
    float viewH = 460.0f;
    if (m_rt) {
        viewH = std::max(100.0f, m_rt->GetSize().height - kHeaderH - 12.0f);
    }
    float contentH = static_cast<float>(m_rows.size()) * (kRowH + kRowGap) + 12.0f;
    m_maxScrollY = std::max(0.0f, contentH - viewH);
    m_scrollY = clampSafe(m_scrollY, 0.0f, m_maxScrollY);
}

void SettingsWindow::rebuildRows() {
    m_rows.clear();
    m_scrollY = 0.0f;
    m_editingRow = -1;
    m_editBuffer.clear();
    if (!m_settings) return;

    auto addToggle = [&](const wchar_t* t, const wchar_t* s, bool* target) {
        ControlRow r;
        r.title = t; r.subtitle = s; r.kind = RowKind::Toggle; r.boolTarget = target;
        m_rows.push_back(std::move(r));
    };

    auto addCycle = [&](const wchar_t* t, const wchar_t* s, RowKind k) {
        ControlRow r;
        r.title = t; r.subtitle = s; r.kind = k;
        m_rows.push_back(std::move(r));
    };

    auto addSlider = [&](const wchar_t* t, const wchar_t* s, float* target, float mn, float mx, bool pct) {
        ControlRow r;
        r.title = t; r.subtitle = s; r.kind = RowKind::Slider;
        r.floatTarget = target; r.minVal = mn; r.maxVal = mx; r.isPercent = pct;
        m_rows.push_back(std::move(r));
    };

    auto addIntSlider = [&](const wchar_t* t, const wchar_t* s, int* target, float mn, float mx) {
        ControlRow r;
        r.title = t; r.subtitle = s; r.kind = RowKind::IntSlider;
        r.intTarget = target; r.minVal = mn; r.maxVal = mx;
        m_rows.push_back(std::move(r));
    };

    auto addTextInput = [&](const wchar_t* t, const wchar_t* s, std::wstring* target, const wchar_t* ph) {
        ControlRow r;
        r.title = t; r.subtitle = s; r.kind = RowKind::TextInput;
        r.textTarget = target; r.placeholder = ph;
        m_rows.push_back(std::move(r));
    };

    if (m_category == 0) {
        addCycle(L"Display Monitor", L"Choose which screen hosts Viz-Notch", RowKind::CycleMonitor);
        addCycle(L"Default Idle Tab", L"Tab opened when expanding with no media", RowKind::CycleTab);
        addCycle(L"See-Through Taskbar", L"Clear, blurred, or tinted with album cover", RowKind::CycleTaskbar);
        addCycle(L"Battery-Saver Throttling", L"Cap ambient animations to 30 FPS and pause particles on battery", RowKind::CycleBatterySaver);
        addToggle(L"Start with Windows", L"Launch Viz-Notch automatically on sign-in", &m_settings->startWithWindows);
        addToggle(L"Auto-Hide in Fullscreen", L"Hide the notch during fullscreen video or games", &m_settings->autoHideFullscreen);
        addToggle(L"Slim Slit on Maximized", L"Shrink to hover slit over maximized windows", &m_settings->slimOnMaximized);
        addToggle(L"Scroll Wheel Volume", L"Adjust system volume by scrolling on the notch", &m_settings->scrollVolume);
        addToggle(L"Swipe Tab Switching", L"Drag or Shift+Scroll to switch expanded tabs", &m_settings->swipeTabs);
        addCycle(L"Software Updates", L"Check GitHub Releases for a newer version of Viz-Notch", RowKind::ActionCheckUpdates);
    } else if (m_category == 1) {
        addToggle(L"Weather Forecast", L"Fetch current weather and next 6 hours", &m_settings->enableWeather);
        addToggle(L"Idle Pill Weather", L"Show temperature icon in the idle notch", &m_settings->showIdleWeather);
        addToggle(L"Use Fahrenheit (\x00B0" L"F)", L"Display temperatures in \x00B0" L"F instead of \x00B0" L"C", &m_settings->useFahrenheit);
        addTextInput(L"Weather City", L"Type a city & press Enter, or click \x00D7 for Auto",
                     &m_settings->weatherCity, L"Auto (Location)");
        addToggle(L"Per-App Sound Mixer", L"Show individual app volume controls", &m_settings->enableMixer);
        addToggle(L"Chikoo Typing Tracker", L"Monitor live WPM via Windows Raw Input", &m_settings->enableChikoo);
        addToggle(L"Chikoo Satellite Bubble", L"Pop out circular WPM badge beside the notch", &m_settings->showChikooBubble);
        addCycle(L"Reset Chikoo Stats", L"Clear session peak WPM and total keystrokes", RowKind::ActionResetChikoo);
        addToggle(L"Clipboard History", L"Capture recent copied text in the Clips notch tab", &m_settings->enableClipboardHistory);
        addToggle(L"Calendar Countdown", L"Show upcoming meetings from Google or calendar.ics", &m_settings->enableCalendar);
    } else if (m_category == 2) {
        addCycle(L"Beat Glow Monitor", L"Assign Beat Glow to its own screen or follow the notch", RowKind::CycleBeatMonitor);
        addCycle(L"Beat Glow Style", L"Pulse, Runner strip, Liquid flow, Comet, or Prism", RowKind::CycleBeatStyle);
        addCycle(L"Beat Reactivity", L"How strongly beats accelerate and boost glow", RowKind::CycleBeatReactivity);
        addCycle(L"Color Theme", L"Match album cover or pick a neon palette", RowKind::CycleBeatColor);
        addSlider(L"Glow Thickness", L"Adjust perimeter and notch neon line thickness", &m_settings->beatGlowThickness, 2.0f, 28.0f, false);
        addSlider(L"Glow Opacity", L"Adjust overall Beat Glow brightness", &m_settings->beatGlowOpacity, 0.15f, 1.0f, true);
        addToggle(L"Outline Around Notch", L"Trace the Beat Glow seamlessly along the notch", &m_settings->beatGlowOutlineNotch);
    } else if (m_category == 3) {
        addCycle(L"Desktop Layer Monitor", L"Assign desktop widgets, lyrics & telemetry to any screen", RowKind::CycleDesktopMonitor);
        addToggle(L"Live Lyrics Mode", L"Switch Desktop Layer between widgets and full-screen Live Lyrics", &m_settings->desktopLiveLyricsMode);
        addCycle(L"Live Lyrics Style", L"Node, Drift, Editorial (AMV), Matrix, or Constellation", RowKind::CycleLyricsStyle);
        addCycle(L"Lyrics Color Scheme", L"Signature, Album Art, Gold, Ice, Rose, Emerald, Ember, or Amethyst", RowKind::CycleLyricsColor);
        addSlider(L"Lyrics Scale", L"Resize Live Lyrics typography and star constellations", &m_settings->liveLyricsScale, 0.70f, 1.40f, true);
        addSlider(L"Lyrics Opacity", L"Adjust Live Lyrics Mode transparency independently", &m_settings->liveLyricsOpacity, 0.20f, 1.00f, true);
        addIntSlider(L"Lyrics Sync Offset", L"Nudge lyric timing earlier (+) or later (-) to match vocals", &m_settings->liveLyricsOffsetMs, -2000.0f, 2000.0f);
        addToggle(L"Lyrics Dark Backdrop", L"Dim wallpaper behind Live Lyrics for crisp legibility", &m_settings->liveLyricsBackdrop);

        addToggle(L"System Telemetry HUD", L"Pin live CPU, RAM, and GPU rings on your desktop", &m_settings->telemetryDesktopEnabled);
        addCycle(L"Telemetry Position", L"Place telemetry HUD at a corner or top-center", RowKind::CycleTelemetryPos);
        addSlider(L"Telemetry Scale", L"Resize the desktop CPU / RAM / GPU telemetry card", &m_settings->telemetryScale, 0.60f, 1.40f, true);

        addCycle(L"Desktop Mode", L"Vinyl, Sleeve, Aura, Event Horizon, Eclipse, or Orrery", RowKind::CycleDesktopMode);
        addCycle(L"Color Scheme", L"Album cover or 11 neon & cosmic space palettes", RowKind::CycleDesktopTheme);
        addCycle(L"Card Surface", L"Frosted dark glass, tinted glass, or floating minimal", RowKind::CycleDesktopCard);
        addCycle(L"Widget Position", L"Place widget at center or any desktop corner", RowKind::CycleDesktopPos);
        addSlider(L"Widget Scale", L"Resize the desktop music or cosmic widget", &m_settings->desktopScale, 0.60f, 1.40f, true);
        addSlider(L"Desktop Layer Opacity", L"Adjust Desktop Layer widget and shader transparency", &m_settings->desktopOpacity, 0.20f, 1.00f, true);
        addToggle(L"Ambient Aura Backdrop", L"Dark cosmic void backdrop for space shader modes", &m_settings->desktopAmbientBackdrop);
        addToggle(L"Audio-Reactive Aura", L"Let aura, corona, and sparks pulse with bass", &m_settings->desktopAudioReactive);
        addToggle(L"Floating Particles", L"Subtle slow-drifting star motes matching theme", &m_settings->desktopParticles);
        addToggle(L"Extra Visual Details", L"Tonearm, peeking vinyl, solar rays, and astrolabe", &m_settings->desktopVinylDetails);
        addToggle(L"Show Track Info", L"Display song title, artist, and progress bar", &m_settings->desktopShowTrackInfo);
        addToggle(L"Hide When Idle", L"Fade out desktop widget when no media is active", &m_settings->desktopHideWhenIdle);
    } else if (m_category == 4) {
        addCycle(L"Clock Face", L"Choose from 7 minimalist, retro, analog, and cosmic clocks", RowKind::CycleClockFace);
        addToggle(L"Show Clock on Desktop", L"Pin the clock face onto your desktop layer", &m_settings->clockDesktopEnabled);
        addCycle(L"Desktop Clock Position", L"Place the clock at top-center, center, or a corner", RowKind::CycleClockPos);
        addSlider(L"Clock Scale", L"Resize the clock face on desktop and Lockscreen", &m_settings->clockScale, 0.60f, 1.40f, true);
        addToggle(L"24-Hour Format", L"Display 00:00\x2013" L"23:59 instead of 12-hour AM/PM", &m_settings->clock24Hour);
        addToggle(L"Show Seconds", L"Display live seconds or sweeping second hand", &m_settings->clockShowSeconds);
        addToggle(L"Show Date", L"Display weekday and date beneath the clock", &m_settings->clockShowDate);
        addCycle(L"Lockscreen Monitor", L"Assign fullscreen Lockscreen to its own screen or follow notch", RowKind::CycleLockMonitor);
        addCycle(L"Lockscreen Idle Timer", L"Auto-launch Lockscreen Layer after inactivity (Ctrl+Alt+L)", RowKind::CycleLockTimeout);
        addCycle(L"Lockscreen Backdrop", L"OLED Black, Ambient Aura, Album Wash, or Live Lyrics", RowKind::CycleLockBackdrop);
        addCycle(L"Lockscreen Layout", L"Classic Center, Editorial Split, or Minimal Corner", RowKind::CycleLockLayout);
        addToggle(L"Lockscreen Media Card", L"Show Now Playing album card in Lockscreen Layer", &m_settings->ambientLockShowMedia);
        addToggle(L"Lockscreen Telemetry", L"Show compact CPU, RAM, and GPU strip on lockscreen", &m_settings->ambientLockShowTelemetry);
        addToggle(L"Interactive Lockscreen", L"Click media buttons without dismissing; unlock via Esc or pill", &m_settings->ambientLockInteractive);
        addToggle(L"OLED Burn-In Protection", L"Gently drift Lockscreen elements over time", &m_settings->ambientLockBurnInShift);
        addCycle(L"Launch Lockscreen", L"Preview fullscreen Lockscreen Desktop Layer immediately", RowKind::ActionPreviewLock);
    } else {
        addToggle(L"Volume HUD", L"Show animated volume bar on volume changes", &m_settings->enableVolumeHud);
        addToggle(L"Battery HUD & Badge", L"Show charging, low, and critical battery alerts", &m_settings->enableBatteryHud);
        addToggle(L"Device & Bluetooth Toasts", L"Show popup when USB or Bluetooth devices connect", &m_settings->enableDeviceHud);
        addToggle(L"Microphone Indicator", L"Show orange indicator while an app uses the mic", &m_settings->enableMicIndicator);
        addToggle(L"Camera Indicator", L"Show green indicator while an app uses the camera", &m_settings->enableCamIndicator);
    }
    clampScroll();
}

void SettingsWindow::render() {
    if (!ensureResources()) return;
    clampScroll();

    D2D1_SIZE_F sz = m_rt->GetSize();
    m_rt->BeginDraw();
    m_rt->Clear(D2D1::ColorF(0.055f, 0.060f, 0.072f, 1.0f));

    D2D1_RECT_F sideBg = D2D1::RectF(0.0f, 0.0f, kSidebarW, sz.height);
    m_rt->FillRectangle(sideBg, m_bgBrush.Get());

    m_borderBrush->SetOpacity(0.10f);
    m_rt->DrawLine({ kSidebarW, 0.0f }, { kSidebarW, sz.height }, m_borderBrush.Get(), 1.0f);

    m_textBrush->SetOpacity(0.98f);
    D2D1_RECT_F brandRect = D2D1::RectF(18.0f, 16.0f, kSidebarW - 12.0f, 40.0f);
    m_rt->DrawTextW(L"Viz-Notch", 9, m_titleFmt.Get(), brandRect, m_textBrush.Get());

    m_subBrush->SetOpacity(0.65f);
    D2D1_RECT_F verRect = D2D1::RectF(18.0f, 38.0f, kSidebarW - 12.0f, 54.0f);
    m_rt->DrawTextW(L"Desktop Suite", 13, m_subFmt.Get(), verRect, m_subBrush.Get());

    const wchar_t* cats[6] = {
        L"General", L"Modules", L"Beat Glow", L"Desktop", L"Clock & Lock", L"HUDs & Privacy"
    };
    const wchar_t* catSubs[6] = {
        L"Display, taskbar, startup, battery-saver, and update behavior",
        L"Weather, mixer, Chikoo typing stats, clipboard history, and calendar",
        L"Audio-reactive perimeter and notch outline lighting",
        L"Live Lyrics, Telemetry HUD, vinyl, sleeve, aurora, and cosmic widgets",
        L"7 clock faces and fullscreen Lockscreen Desktop Layer (Ctrl+Alt+L)",
        L"System HUDs, Bluetooth toasts, and privacy dots"
    };

    for (int i = 0; i < 6; ++i) {
        float top = 68.0f + i * 38.0f;
        D2D1_RECT_F item = D2D1::RectF(12.0f, top, kSidebarW - 12.0f, top + 32.0f);
        if (m_category == i) {
            m_cardBrush->SetOpacity(1.0f);
            m_rt->FillRoundedRectangle(D2D1::RoundedRect(item, 8.0f, 8.0f), m_cardBrush.Get());
            m_accentBrush->SetOpacity(1.0f);
            m_rt->FillRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(item.left + 3.0f, item.top + 8.0f, item.left + 6.0f, item.bottom - 8.0f), 1.5f, 1.5f),
                m_accentBrush.Get());
        }
        auto* b = (m_category == i) ? m_textBrush.Get() : m_subBrush.Get();
        b->SetOpacity(m_category == i ? 1.0f : 0.85f);
        D2D1_RECT_F txt = D2D1::RectF(item.left + 14.0f, item.top + 6.0f, item.right - 8.0f, item.bottom);
        m_rt->DrawTextW(cats[i], static_cast<UINT32>(std::wcslen(cats[i])), m_labelFmt.Get(), txt, b);
    }

    const float contentX = kSidebarW + 20.0f;
    const float contentR = sz.width - (m_maxScrollY > 0.5f ? 26.0f : 20.0f);

    m_textBrush->SetOpacity(1.0f);
    D2D1_RECT_F hdr = D2D1::RectF(contentX, 14.0f, contentR, 38.0f);
    m_rt->DrawTextW(cats[m_category], static_cast<UINT32>(std::wcslen(cats[m_category])),
        m_titleFmt.Get(), hdr, m_textBrush.Get());

    m_subBrush->SetOpacity(0.78f);
    D2D1_RECT_F hdrSub = D2D1::RectF(contentX, 38.0f, contentR, 56.0f);
    m_rt->DrawTextW(catSubs[m_category], static_cast<UINT32>(std::wcslen(catSubs[m_category])),
        m_subFmt.Get(), hdrSub, m_subBrush.Get());

    D2D1_RECT_F clipRect = D2D1::RectF(kSidebarW + 1.0f, kHeaderH, sz.width, sz.height - 6.0f);
    m_rt->PushAxisAlignedClip(clipRect, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);

    for (size_t i = 0; i < m_rows.size(); ++i) {
        auto& row = m_rows[i];
        float top = kHeaderH + 4.0f + static_cast<float>(i) * (kRowH + kRowGap) - m_scrollY;
        D2D1_RECT_F card = D2D1::RectF(contentX, top, contentR, top + kRowH);
        row.hitRect = card;

        if (card.bottom < kHeaderH || card.top > sz.height) continue;

        bool hot = (static_cast<int>(i) == m_hoveredRow ||
                    static_cast<int>(i) == m_draggingSliderRow ||
                    static_cast<int>(i) == m_editingRow);
        m_cardBrush->SetOpacity(hot ? 1.0f : 0.72f);
        m_rt->FillRoundedRectangle(D2D1::RoundedRect(card, 10.0f, 10.0f), m_cardBrush.Get());

        m_borderBrush->SetOpacity(hot ? 0.16f : 0.06f);
        m_rt->DrawRoundedRectangle(D2D1::RoundedRect(card, 10.0f, 10.0f), m_borderBrush.Get(), 1.0f);

        bool isSlider = (row.kind == RowKind::Slider || row.kind == RowKind::IntSlider);
        bool isTextInput = (row.kind == RowKind::TextInput);
        bool isMonitorRow = (row.kind == RowKind::CycleMonitor ||
                             row.kind == RowKind::CycleBeatMonitor ||
                             row.kind == RowKind::CycleDesktopMonitor ||
                             row.kind == RowKind::CycleLockMonitor);
        float rightReserve = isSlider ? 196.0f : ((isMonitorRow || isTextInput) ? 186.0f : 168.0f);

        m_textBrush->SetOpacity(0.96f);
        D2D1_RECT_F tRect = D2D1::RectF(card.left + 14.0f, card.top + 8.0f, card.right - rightReserve, card.top + 27.0f);
        m_rt->DrawTextW(row.title.c_str(), static_cast<UINT32>(row.title.size()), m_labelFmt.Get(), tRect, m_textBrush.Get());

        m_subBrush->SetOpacity(0.84f);
        D2D1_RECT_F sRect = D2D1::RectF(card.left + 14.0f, card.top + 27.0f, card.right - rightReserve, card.bottom - 5.0f);
        m_rt->DrawTextW(row.subtitle.c_str(), static_cast<UINT32>(row.subtitle.size()), m_subFmt.Get(), sRect, m_subBrush.Get());

        float cy = (card.top + card.bottom) * 0.5f;

        if (row.kind == RowKind::Toggle && row.boolTarget) {
            bool on = *row.boolTarget;
            D2D1_RECT_F track = D2D1::RectF(card.right - 54.0f, cy - 11.0f, card.right - 14.0f, cy + 11.0f);
            if (on) {
                m_accentBrush->SetOpacity(0.92f);
                m_rt->FillRoundedRectangle(D2D1::RoundedRect(track, 11.0f, 11.0f), m_accentBrush.Get());
            } else {
                m_subBrush->SetOpacity(0.28f);
                m_rt->FillRoundedRectangle(D2D1::RoundedRect(track, 11.0f, 11.0f), m_subBrush.Get());
            }
            float thumbX = on ? (track.right - 11.0f) : (track.left + 11.0f);
            m_textBrush->SetOpacity(1.0f);
            m_rt->FillEllipse(D2D1::Ellipse({ thumbX, cy }, 8.0f, 8.0f), m_textBrush.Get());
        } else if (isSlider && (row.floatTarget || row.intTarget)) {
            float rawVal = (row.kind == RowKind::IntSlider && row.intTarget)
                ? static_cast<float>(*row.intTarget)
                : *row.floatTarget;
            float val = clampSafe(rawVal, row.minVal, row.maxVal);
            float norm = (row.maxVal > row.minVal) ? ((val - row.minVal) / (row.maxVal - row.minVal)) : 0.0f;

            D2D1_RECT_F tr = D2D1::RectF(card.right - 184.0f, cy - 3.0f, card.right - 66.0f, cy + 3.0f);
            row.sliderTrack = tr;

            m_subBrush->SetOpacity(0.28f);
            m_rt->FillRoundedRectangle(D2D1::RoundedRect(tr, 3.0f, 3.0f), m_subBrush.Get());

            float fillR = tr.left + (tr.right - tr.left) * norm;
            m_accentBrush->SetOpacity(0.95f);
            m_rt->FillRoundedRectangle(
                D2D1::RoundedRect(D2D1::RectF(tr.left, tr.top, std::max(tr.left + 4.0f, fillR), tr.bottom), 3.0f, 3.0f),
                m_accentBrush.Get());

            m_textBrush->SetOpacity(1.0f);
            m_rt->FillEllipse(D2D1::Ellipse({ fillR, cy }, 6.5f, 6.5f), m_textBrush.Get());

            wchar_t valBuf[32] = {};
            if (row.kind == RowKind::IntSlider) {
                int iv = static_cast<int>(std::round(val));
                std::swprintf(valBuf, ARRAYSIZE(valBuf), iv > 0 ? L"+%d ms" : L"%d ms", iv);
            } else if (row.isPercent) {
                std::swprintf(valBuf, ARRAYSIZE(valBuf), L"%d%%", static_cast<int>(std::round(val * 100.0f)));
            } else {
                std::swprintf(valBuf, ARRAYSIZE(valBuf), L"%d px", static_cast<int>(std::round(val)));
            }
            m_textBrush->SetOpacity(0.92f);
            D2D1_RECT_F valRect = D2D1::RectF(card.right - 62.0f, cy - 10.0f, card.right - 8.0f, cy + 10.0f);
            m_rt->DrawTextW(valBuf, static_cast<UINT32>(std::wcslen(valBuf)), m_pillFmt.Get(), valRect, m_textBrush.Get());
        } else if (row.kind == RowKind::TextInput && row.textTarget) {
            bool editing = (static_cast<int>(i) == m_editingRow);
            const float boxW = 168.0f;
            D2D1_RECT_F box = D2D1::RectF(card.right - boxW - 12.0f, cy - 13.5f, card.right - 12.0f, cy + 13.5f);

            m_bgBrush->SetOpacity(editing ? 0.95f : 0.65f);
            m_rt->FillRoundedRectangle(D2D1::RoundedRect(box, 8.0f, 8.0f), m_bgBrush.Get());

            auto* borderBr = editing ? m_accentBrush.Get() : m_borderBrush.Get();
            borderBr->SetOpacity(editing ? 0.90f : 0.16f);
            m_rt->DrawRoundedRectangle(D2D1::RoundedRect(box, 8.0f, 8.0f), borderBr, editing ? 1.4f : 1.0f);

            bool hasPinned = !row.textTarget->empty();
            std::wstring display = editing
                ? (m_editBuffer + L"|")
                : (hasPinned ? *row.textTarget : row.placeholder);

            float textRight = (!editing && hasPinned) ? (box.right - 24.0f) : (box.right - 8.0f);
            D2D1_RECT_F textBox = D2D1::RectF(box.left + 8.0f, box.top, textRight, box.bottom);

            auto* txtBr = (editing || hasPinned) ? m_textBrush.Get() : m_subBrush.Get();
            txtBr->SetOpacity((editing || hasPinned) ? 0.96f : 0.72f);
            m_rt->DrawTextW(display.c_str(), static_cast<UINT32>(display.size()),
                m_pillFmt.Get(), textBox, txtBr, D2D1_DRAW_TEXT_OPTIONS_CLIP);

            if (!editing && hasPinned) {
                D2D1_RECT_F clearRect = D2D1::RectF(box.right - 24.0f, box.top, box.right - 4.0f, box.bottom);
                m_subBrush->SetOpacity(0.82f);
                m_rt->DrawTextW(L"\x00D7", 1, m_pillFmt.Get(), clearRect, m_subBrush.Get());
            }
        } else {
            std::wstring pillText;
            if (row.kind == RowKind::CycleMonitor && m_settings) {
                if (m_monitors.empty()) {
                    pillText = L"Primary";
                } else {
                    int idx = clampSafe(m_settings->monitorIndex, 0, static_cast<int>(m_monitors.size()) - 1);
                    pillText = m_monitors[idx].label;
                }
            } else if (row.kind == RowKind::CycleBeatMonitor && m_settings) {
                pillText = layerMonitorLabel(m_settings->beatGlowMonitorIndex, m_monitors);
            } else if (row.kind == RowKind::CycleDesktopMonitor && m_settings) {
                pillText = layerMonitorLabel(m_settings->desktopMonitorIndex, m_monitors);
            } else if (row.kind == RowKind::CycleLockMonitor && m_settings) {
                pillText = layerMonitorLabel(m_settings->ambientLockMonitorIndex, m_monitors);
            } else if (row.kind == RowKind::CycleTab && m_settings) {
                pillText = tabName(m_settings->defaultIdleTab);
            } else if (row.kind == RowKind::CycleTaskbar && m_settings) {
                pillText = taskbarModeName(m_settings->taskbarMode);
            } else if (row.kind == RowKind::CycleBatterySaver && m_settings) {
                pillText = batterySaverModeName(m_settings->batterySaverMode);
            } else if (row.kind == RowKind::CycleBeatStyle && m_settings) {
                pillText = beatStyleName(m_settings->beatGlowMode);
            } else if (row.kind == RowKind::CycleBeatReactivity && m_settings) {
                pillText = beatReactivityName(m_settings->beatGlowReactivity);
            } else if (row.kind == RowKind::CycleBeatColor && m_settings) {
                pillText = beatColorName(m_settings->beatGlowColorTheme);
            } else if (row.kind == RowKind::CycleDesktopMode && m_settings) {
                pillText = desktopModeName(m_settings->desktopMode);
            } else if (row.kind == RowKind::CycleDesktopTheme && m_settings) {
                pillText = desktopThemeName(m_settings->desktopColorTheme);
            } else if (row.kind == RowKind::CycleDesktopCard && m_settings) {
                pillText = desktopCardName(m_settings->desktopCardStyle);
            } else if (row.kind == RowKind::CycleDesktopPos && m_settings) {
                pillText = desktopPosName(m_settings->desktopPosition);
            } else if (row.kind == RowKind::CycleLyricsStyle && m_settings) {
                pillText = LiveLyricsRenderer::styleName(m_settings->liveLyricsStyle);
            } else if (row.kind == RowKind::CycleLyricsColor && m_settings) {
                pillText = LiveLyricsRenderer::colorThemeName(m_settings->liveLyricsColorTheme);
            } else if (row.kind == RowKind::CycleTelemetryPos && m_settings) {
                pillText = telemetryPosName(m_settings->telemetryDesktopPosition);
            } else if (row.kind == RowKind::CycleClockFace && m_settings) {
                pillText = ClockFaceRenderer::styleName(m_settings->clockFace);
            } else if (row.kind == RowKind::CycleClockPos && m_settings) {
                pillText = clockPosName(m_settings->clockDesktopPosition);
            } else if (row.kind == RowKind::CycleLockTimeout && m_settings) {
                pillText = lockTimeoutName(m_settings->ambientLockIdleMinutes);
            } else if (row.kind == RowKind::CycleLockBackdrop && m_settings) {
                pillText = AmbientLockOverlay::backdropName(m_settings->ambientLockBackdrop);
            } else if (row.kind == RowKind::CycleLockLayout && m_settings) {
                pillText = AmbientLockOverlay::layoutName(m_settings->ambientLockLayout);
            } else if (row.kind == RowKind::ActionPreviewLock) {
                pillText = L"Preview Now";
            } else if (row.kind == RowKind::ActionCheckUpdates) {
                pillText = std::wstring(L"v") + UpdateChecker::kCurrentVersion + L" \x2022 Check";
            } else {
                pillText = L"Reset Now";
            }

            float pillW = isMonitorRow ? 168.0f
                        : (row.kind == RowKind::CycleDesktopMode ||
                           row.kind == RowKind::CycleDesktopTheme ||
                           row.kind == RowKind::CycleLyricsStyle ||
                           row.kind == RowKind::CycleLyricsColor ||
                           row.kind == RowKind::CycleClockFace ||
                           row.kind == RowKind::CycleLockBackdrop ||
                           row.kind == RowKind::CycleLockLayout ||
                           row.kind == RowKind::ActionCheckUpdates) ? 136.0f
                        : 118.0f;
            D2D1_RECT_F pill = D2D1::RectF(card.right - pillW - 12.0f, cy - 13.5f, card.right - 12.0f, cy + 13.5f);
            m_accentBrush->SetOpacity(row.kind == RowKind::ActionResetChikoo ? 0.20f : 0.24f);
            m_rt->FillRoundedRectangle(D2D1::RoundedRect(pill, 8.0f, 8.0f), m_accentBrush.Get());

            m_textBrush->SetOpacity(0.96f);
            m_rt->DrawTextW(pillText.c_str(), static_cast<UINT32>(pillText.size()),
                m_pillFmt.Get(), pill, m_textBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
    }

    m_rt->PopAxisAlignedClip();

    if (m_maxScrollY > 0.5f) {
        float trackTop = kHeaderH + 6.0f;
        float trackBot = sz.height - 12.0f;
        float trackH = std::max(20.0f, trackBot - trackTop);
        float totalH = trackH + m_maxScrollY;
        float thumbH = std::max(32.0f, trackH * (trackH / totalH));
        float thumbY = trackTop + (trackH - thumbH) * (m_scrollY / m_maxScrollY);

        D2D1_RECT_F sb = D2D1::RectF(sz.width - 11.0f, thumbY, sz.width - 6.0f, thumbY + thumbH);
        m_subBrush->SetOpacity(0.38f);
        m_rt->FillRoundedRectangle(D2D1::RoundedRect(sb, 2.5f, 2.5f), m_subBrush.Get());
    }

    HRESULT hr = m_rt->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        discardResources();
    }
}

void SettingsWindow::updateSliderAt(int rowIdx, float x) {
    if (!m_settings || rowIdx < 0 || rowIdx >= static_cast<int>(m_rows.size())) return;
    auto& row = m_rows[rowIdx];

    float trackW = std::max(1.0f, row.sliderTrack.right - row.sliderTrack.left);
    float norm = clampSafe((x - row.sliderTrack.left) / trackW, 0.0f, 1.0f);
    float newVal = row.minVal + norm * (row.maxVal - row.minVal);

    if (row.kind == RowKind::Slider && row.floatTarget) {
        *row.floatTarget = newVal;
    } else if (row.kind == RowKind::IntSlider && row.intTarget) {
        int snapped = static_cast<int>(std::round(newVal / 50.0f)) * 50;
        *row.intTarget = clampSafe(snapped, static_cast<int>(row.minVal), static_cast<int>(row.maxVal));
    } else {
        return;
    }

    if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void SettingsWindow::commitTextEdit(bool save) {
    if (m_editingRow < 0 || m_editingRow >= static_cast<int>(m_rows.size())) {
        m_editingRow = -1;
        m_editBuffer.clear();
        return;
    }

    auto& row = m_rows[m_editingRow];
    if (save && row.kind == RowKind::TextInput && row.textTarget && m_settings) {
        std::wstring trimmed = trimCity(m_editBuffer);
        if (*row.textTarget != trimmed) {
            *row.textTarget = trimmed;
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
        }
    }

    m_editingRow = -1;
    m_editBuffer.clear();
    if (m_hwnd) InvalidateRect(m_hwnd, nullptr, FALSE);
}

void SettingsWindow::handleClick(float x, float y) {
    if (!m_settings) return;

    if (m_editingRow >= 0 && m_editingRow < static_cast<int>(m_rows.size())) {
        if (!ptInRect(x, y, m_rows[m_editingRow].hitRect)) {
            commitTextEdit(true);
        }
    }

    if (x < kSidebarW) {
        for (int i = 0; i < 6; ++i) {
            float top = 68.0f + i * 38.0f;
            if (y >= top && y <= top + 32.0f) {
                if (m_category != i) {
                    m_category = i;
                    m_hoveredRow = -1;
                    m_draggingSliderRow = -1;
                    rebuildRows();
                    InvalidateRect(m_hwnd, nullptr, FALSE);
                }
                return;
            }
        }
        return;
    }

    if (y < kHeaderH) return;

    for (size_t i = 0; i < m_rows.size(); ++i) {
        const auto& row = m_rows[i];
        if (!ptInRect(x, y, row.hitRect)) continue;

        if (row.kind == RowKind::TextInput && row.textTarget) {
            if (m_editingRow != static_cast<int>(i) &&
                !row.textTarget->empty() &&
                x >= row.hitRect.right - 36.0f) {
                row.textTarget->clear();
                SettingsStore::save(*m_settings);
                if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
                InvalidateRect(m_hwnd, nullptr, FALSE);
                return;
            }
            m_editingRow = static_cast<int>(i);
            m_editBuffer = *row.textTarget;
            SetFocus(m_hwnd);
            InvalidateRect(m_hwnd, nullptr, FALSE);
            return;
        }

        if ((row.kind == RowKind::Slider && row.floatTarget) ||
            (row.kind == RowKind::IntSlider && row.intTarget)) {
            m_draggingSliderRow = static_cast<int>(i);
            SetCapture(m_hwnd);
            updateSliderAt(m_draggingSliderRow, x);
            return;
        }

        if (row.kind == RowKind::Toggle && row.boolTarget) {
            *row.boolTarget = !(*row.boolTarget);
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
        } else if (row.kind == RowKind::CycleMonitor) {
            if (!m_monitors.empty()) {
                m_settings->monitorIndex = (m_settings->monitorIndex + 1) % static_cast<int>(m_monitors.size());
                SettingsStore::save(*m_settings);
                if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
            }
        } else if (row.kind == RowKind::CycleBeatMonitor) {
            m_settings->beatGlowMonitorIndex = nextLayerMonitor(m_settings->beatGlowMonitorIndex, m_monitors.size());
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
        } else if (row.kind == RowKind::CycleDesktopMonitor) {
            m_settings->desktopMonitorIndex = nextLayerMonitor(m_settings->desktopMonitorIndex, m_monitors.size());
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
        } else if (row.kind == RowKind::CycleLockMonitor) {
            m_settings->ambientLockMonitorIndex = nextLayerMonitor(m_settings->ambientLockMonitorIndex, m_monitors.size());
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
        } else if (row.kind == RowKind::CycleTab) {
            m_settings->defaultIdleTab = (m_settings->defaultIdleTab + 1) % 7;
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
        } else if (row.kind == RowKind::CycleTaskbar) {
            m_settings->taskbarMode = (m_settings->taskbarMode + 1) % 4;
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
        } else if (row.kind == RowKind::CycleBatterySaver) {
            m_settings->batterySaverMode = (m_settings->batterySaverMode + 1) % 3;
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
        } else if (row.kind == RowKind::CycleBeatStyle) {
            m_settings->beatGlowMode = (m_settings->beatGlowMode + 1) % 6;
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
        } else if (row.kind == RowKind::CycleBeatReactivity) {
            m_settings->beatGlowReactivity = (m_settings->beatGlowReactivity + 1) % 4;
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
        } else if (row.kind == RowKind::CycleBeatColor) {
            m_settings->beatGlowColorTheme = (m_settings->beatGlowColorTheme + 1) % 5;
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
        } else if (row.kind == RowKind::CycleDesktopMode) {
            m_settings->desktopMode = (m_settings->desktopMode + 1) % 7;
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
        } else if (row.kind == RowKind::CycleDesktopTheme) {
            m_settings->desktopColorTheme = (m_settings->desktopColorTheme + 1) % 12;
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
        } else if (row.kind == RowKind::CycleDesktopCard) {
            m_settings->desktopCardStyle = (m_settings->desktopCardStyle + 1) % 3;
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
        } else if (row.kind == RowKind::CycleDesktopPos) {
            m_settings->desktopPosition = (m_settings->desktopPosition + 1) % 5;
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
        } else if (row.kind == RowKind::CycleLyricsStyle) {
            m_settings->liveLyricsStyle = (m_settings->liveLyricsStyle + 1) % 5;
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
        } else if (row.kind == RowKind::CycleLyricsColor) {
            m_settings->liveLyricsColorTheme = (m_settings->liveLyricsColorTheme + 1) % 8;
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
        } else if (row.kind == RowKind::CycleTelemetryPos) {
            m_settings->telemetryDesktopPosition = (m_settings->telemetryDesktopPosition + 1) % 5;
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
        } else if (row.kind == RowKind::CycleClockFace) {
            m_settings->clockFace = (m_settings->clockFace + 1) % 7;
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
        } else if (row.kind == RowKind::CycleClockPos) {
            m_settings->clockDesktopPosition = (m_settings->clockDesktopPosition + 1) % 5;
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
        } else if (row.kind == RowKind::CycleLockTimeout) {
            m_settings->ambientLockIdleMinutes = nextLockTimeout(m_settings->ambientLockIdleMinutes);
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
        } else if (row.kind == RowKind::CycleLockBackdrop) {
            m_settings->ambientLockBackdrop = (m_settings->ambientLockBackdrop + 1) % 4;
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
        } else if (row.kind == RowKind::CycleLockLayout) {
            m_settings->ambientLockLayout = (m_settings->ambientLockLayout + 1) % 3;
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
        } else if (row.kind == RowKind::ActionPreviewLock) {
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_AMBIENT_LOCK_TRIGGER, 0, 0);
        } else if (row.kind == RowKind::ActionResetChikoo) {
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_CHIKOO_RESET_REQ, 0, 0);
        } else if (row.kind == RowKind::ActionCheckUpdates) {
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_UPDATE_ACTION_REQ, 0, 0);
        }

        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }
}

LRESULT SettingsWindow::handleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(m_hwnd, &ps);
        render();
        EndPaint(m_hwnd, &ps);
        return 0;
    }
    case WM_DPICHANGED: {
        UINT newDpi = HIWORD(wParam);
        auto* suggested = reinterpret_cast<const RECT*>(lParam);
        if (suggested) {
            SetWindowPos(m_hwnd, nullptr,
                suggested->left, suggested->top,
                suggested->right - suggested->left,
                suggested->bottom - suggested->top,
                SWP_NOZORDER | SWP_NOACTIVATE);
        }
        if (m_rt && newDpi >= 48) {
            m_rt->SetDpi(static_cast<float>(newDpi), static_cast<float>(newDpi));
            RECT rc = {};
            GetClientRect(m_hwnd, &rc);
            m_rt->Resize(D2D1::SizeU(
                std::max<UINT>(1, rc.right - rc.left),
                std::max<UINT>(1, rc.bottom - rc.top)));
            clampScroll();
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_SIZE:
        if (m_rt) {
            m_rt->Resize(D2D1::SizeU(LOWORD(lParam), HIWORD(lParam)));
            clampScroll();
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_MOUSEWHEEL: {
        if (m_maxScrollY > 0.5f) {
            short delta = GET_WHEEL_DELTA_WPARAM(wParam);
            m_scrollY = clampSafe(m_scrollY - (static_cast<float>(delta) / 120.0f) * 44.0f, 0.0f, m_maxScrollY);
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        float dpi = safeWindowDpi(m_hwnd);
        float x = static_cast<float>(GET_X_LPARAM(lParam)) * 96.0f / dpi;
        float y = static_cast<float>(GET_Y_LPARAM(lParam)) * 96.0f / dpi;

        if (m_draggingSliderRow >= 0) {
            updateSliderAt(m_draggingSliderRow, x);
            return 0;
        }

        int nextHover = -1;
        if (y >= kHeaderH && x >= kSidebarW) {
            for (size_t i = 0; i < m_rows.size(); ++i) {
                if (ptInRect(x, y, m_rows[i].hitRect)) {
                    nextHover = static_cast<int>(i);
                    break;
                }
            }
        }
        if (nextHover != m_hoveredRow) {
            m_hoveredRow = nextHover;
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        float dpi = safeWindowDpi(m_hwnd);
        float x = static_cast<float>(GET_X_LPARAM(lParam)) * 96.0f / dpi;
        float y = static_cast<float>(GET_Y_LPARAM(lParam)) * 96.0f / dpi;
        handleClick(x, y);
        return 0;
    }
    case WM_LBUTTONUP:
        if (m_draggingSliderRow >= 0) {
            m_draggingSliderRow = -1;
            ReleaseCapture();
            if (m_settings) SettingsStore::save(*m_settings);
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_CAPTURECHANGED:
        if (m_draggingSliderRow >= 0) {
            m_draggingSliderRow = -1;
            if (m_settings) SettingsStore::save(*m_settings);
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_CHAR: {
        if (m_editingRow >= 0) {
            wchar_t ch = static_cast<wchar_t>(wParam);
            if (ch == L'\r') {
                commitTextEdit(true);
            } else if (ch == 0x1B) { // Escape
                commitTextEdit(false);
            } else if (ch == L'\b') {
                if (!m_editBuffer.empty()) {
                    m_editBuffer.pop_back();
                    InvalidateRect(m_hwnd, nullptr, FALSE);
                }
            } else if (ch >= 32 && m_editBuffer.size() < 48) {
                m_editBuffer.push_back(ch);
                InvalidateRect(m_hwnd, nullptr, FALSE);
            }
            return 0;
        }
        break;
    }
    case WM_KILLFOCUS:
        if (m_editingRow >= 0) {
            commitTextEdit(true);
        }
        return 0;
    case WM_DESTROY:
        discardResources();
        m_hwnd = nullptr;
        return 0;
    }
    return DefWindowProcW(m_hwnd, msg, wParam, lParam);
}