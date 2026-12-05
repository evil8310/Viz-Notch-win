#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "settings_window.hpp"
#include <dwmapi.h>
#include <windowsx.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>

namespace {
    constexpr wchar_t kSettingsClassName[] = L"VizNotchSettingsWindowClass";
    constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;
    constexpr float kSidebarW = 152.0f;

    bool ptInRect(float x, float y, const D2D1_RECT_F& r) {
        return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
    }

    const wchar_t* tabName(int tab) {
        switch (tab) {
        case 0: return L"Media";
        case 1: return L"Weather";
        case 2: return L"Mixer";
        case 3: return L"Chikoo";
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
}

void SettingsWindow::open(HINSTANCE hInstance, HWND ownerHwnd, AppSettings* settings,
                          const std::vector<MonitorEntry>& monitors) {
    m_ownerHwnd = ownerHwnd;
    m_settings = settings;
    m_monitors = monitors;

    if (!hInstance) hInstance = GetModuleHandleW(nullptr);

    if (m_hwnd && IsWindow(m_hwnd)) {
        rebuildRows();
        ShowWindow(m_hwnd, SW_RESTORE);
        BringWindowToTop(m_hwnd);
        SetForegroundWindow(m_hwnd);
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return;
    }

    WNDCLASSEXW existing = {};
    if (!GetClassInfoExW(hInstance, kSettingsClassName, &existing)) {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = sWndProc;
        wc.hInstance = hInstance;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        wc.lpszClassName = kSettingsClassName;
        if (!RegisterClassExW(&wc)) return;
    }

    float dpi = static_cast<float>(GetDpiForSystem());
    int winW = static_cast<int>(std::round(610.0f * dpi / 96.0f));
    int winH = static_cast<int>(std::round(545.0f * dpi / 96.0f));

    RECT workArea = {};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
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
    ShowWindow(m_hwnd, SW_SHOWNORMAL);
    UpdateWindow(m_hwnd);
    BringWindowToTop(m_hwnd);
    SetForegroundWindow(m_hwnd);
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
            17.0f, L"en-US", &m_titleFmt);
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
        float dpi = static_cast<float>(GetDpiForWindow(m_hwnd));
        m_rt->SetDpi(dpi, dpi);

        m_rt->CreateSolidColorBrush(D2D1::ColorF(0.08f, 0.085f, 0.095f, 1.0f), &m_bgBrush);
        m_rt->CreateSolidColorBrush(D2D1::ColorF(0.14f, 0.145f, 0.165f, 1.0f), &m_cardBrush);
        m_rt->CreateSolidColorBrush(D2D1::ColorF(0.95f, 0.96f, 0.98f, 1.0f), &m_textBrush);
        m_rt->CreateSolidColorBrush(D2D1::ColorF(0.62f, 0.65f, 0.72f, 1.0f), &m_subBrush);
        m_rt->CreateSolidColorBrush(D2D1::ColorF(0.24f, 0.84f, 0.56f, 1.0f), &m_accentBrush);
    }
    return true;
}

void SettingsWindow::discardResources() {
    m_bgBrush.Reset();
    m_cardBrush.Reset();
    m_textBrush.Reset();
    m_subBrush.Reset();
    m_accentBrush.Reset();
    m_rt.Reset();
}

void SettingsWindow::rebuildRows() {
    m_rows.clear();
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

    if (m_category == 0) {
        addCycle(L"Display Monitor", L"Choose which screen hosts Viz-Notch", RowKind::CycleMonitor);
        addCycle(L"Default Idle Tab", L"Tab opened when expanding with no media", RowKind::CycleTab);
        addCycle(L"See-Through Taskbar", L"Clear, blurred, or tinted with album cover", RowKind::CycleTaskbar);
        addToggle(L"Start with Windows", L"Launch Viz-Notch automatically on sign-in", &m_settings->startWithWindows);
        addToggle(L"Auto-Hide in Fullscreen", L"Hide the notch during fullscreen video or games", &m_settings->autoHideFullscreen);
        addToggle(L"Slim Slit on Maximized", L"Shrink to hover slit over maximized windows", &m_settings->slimOnMaximized);
        addToggle(L"Scroll Wheel Volume", L"Adjust system volume by scrolling on the notch", &m_settings->scrollVolume);
        addToggle(L"Swipe Tab Switching", L"Drag or Shift+Scroll to switch expanded tabs", &m_settings->swipeTabs);
    } else if (m_category == 1) {
        addToggle(L"Weather Forecast", L"Fetch current weather and next 6 hours", &m_settings->enableWeather);
        addToggle(L"Idle Pill Weather", L"Show temperature icon in the idle notch", &m_settings->showIdleWeather);
        addToggle(L"Use Fahrenheit (\x00B0" L"F)", L"Display temperatures in \x00B0" L"F instead of \x00B0" L"C", &m_settings->useFahrenheit);
        addToggle(L"Per-App Sound Mixer", L"Show individual app volume controls", &m_settings->enableMixer);
        addToggle(L"Chikoo Typing Tracker", L"Monitor live WPM via Windows Raw Input", &m_settings->enableChikoo);
        addToggle(L"Chikoo Satellite Bubble", L"Pop out circular WPM badge beside the notch", &m_settings->showChikooBubble);
        addCycle(L"Reset Chikoo Stats", L"Clear session peak WPM and total keystrokes", RowKind::ActionResetChikoo);
    } else if (m_category == 2) {
        addCycle(L"Beat Glow Style", L"Pulse, Runner strip, Liquid flow, Comet, or Prism", RowKind::CycleBeatStyle);
        addCycle(L"Beat Reactivity", L"How strongly beats accelerate and boost glow", RowKind::CycleBeatReactivity);
        addCycle(L"Color Theme", L"Match album cover or pick a neon palette", RowKind::CycleBeatColor);
        addSlider(L"Glow Thickness", L"Adjust perimeter and notch neon line thickness", &m_settings->beatGlowThickness, 2.0f, 28.0f, false);
        addSlider(L"Glow Opacity", L"Adjust overall Beat Glow brightness", &m_settings->beatGlowOpacity, 0.15f, 1.0f, true);
        addToggle(L"Outline Around Notch", L"Trace the Beat Glow seamlessly along the notch", &m_settings->beatGlowOutlineNotch);
    } else {
        addToggle(L"Volume HUD", L"Show animated volume bar on volume changes", &m_settings->enableVolumeHud);
        addToggle(L"Battery HUD & Badge", L"Show charging, low, and critical battery alerts", &m_settings->enableBatteryHud);
        addToggle(L"Audio Device Toast", L"Show popup when headphones or earbuds connect", &m_settings->enableDeviceHud);
        addToggle(L"Microphone Indicator", L"Show orange indicator while an app uses the mic", &m_settings->enableMicIndicator);
        addToggle(L"Camera Indicator", L"Show green indicator while an app uses the camera", &m_settings->enableCamIndicator);
    }
}

void SettingsWindow::render() {
    if (!ensureResources()) return;

    D2D1_SIZE_F sz = m_rt->GetSize();
    m_rt->BeginDraw();
    m_rt->Clear(D2D1::ColorF(0.06f, 0.065f, 0.075f, 1.0f));

    D2D1_RECT_F sideBg = D2D1::RectF(0.0f, 0.0f, kSidebarW, sz.height);
    m_rt->FillRectangle(sideBg, m_bgBrush.Get());

    m_textBrush->SetOpacity(0.95f);
    D2D1_RECT_F brandRect = D2D1::RectF(18.0f, 18.0f, kSidebarW - 12.0f, 44.0f);
    m_rt->DrawTextW(L"Viz-Notch", 8, m_titleFmt.Get(), brandRect, m_textBrush.Get());

    const wchar_t* cats[4] = { L"General", L"Modules", L"Beat Glow", L"HUDs & Privacy" };
    for (int i = 0; i < 4; ++i) {
        float top = 62.0f + i * 38.0f;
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
    const float contentR = sz.width - 20.0f;
    D2D1_RECT_F hdr = D2D1::RectF(contentX, 18.0f, contentR, 44.0f);
    m_textBrush->SetOpacity(1.0f);
    m_rt->DrawTextW(cats[m_category], static_cast<UINT32>(std::wcslen(cats[m_category])),
        m_titleFmt.Get(), hdr, m_textBrush.Get());

    const float startY = 54.0f;
    const float rowH = 50.0f;
    const float gap = 6.0f;

    for (size_t i = 0; i < m_rows.size(); ++i) {
        auto& row = m_rows[i];
        float top = startY + static_cast<float>(i) * (rowH + gap);
        D2D1_RECT_F card = D2D1::RectF(contentX, top, contentR, top + rowH);
        row.hitRect = card;

        m_cardBrush->SetOpacity((static_cast<int>(i) == m_hoveredRow || static_cast<int>(i) == m_draggingSliderRow) ? 1.0f : 0.72f);
        m_rt->FillRoundedRectangle(D2D1::RoundedRect(card, 10.0f, 10.0f), m_cardBrush.Get());

        float rightReserve = (row.kind == RowKind::Slider) ? 185.0f : 165.0f;
        m_textBrush->SetOpacity(0.96f);
        D2D1_RECT_F tRect = D2D1::RectF(card.left + 14.0f, card.top + 8.0f, card.right - rightReserve, card.top + 26.0f);
        m_rt->DrawTextW(row.title.c_str(), static_cast<UINT32>(row.title.size()), m_labelFmt.Get(), tRect, m_textBrush.Get());

        m_subBrush->SetOpacity(0.85f);
        D2D1_RECT_F sRect = D2D1::RectF(card.left + 14.0f, card.top + 26.0f, card.right - rightReserve, card.bottom - 4.0f);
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
        } else if (row.kind == RowKind::Slider && row.floatTarget) {
            float val = std::clamp(*row.floatTarget, row.minVal, row.maxVal);
            float norm = (row.maxVal > row.minVal) ? ((val - row.minVal) / (row.maxVal - row.minVal)) : 0.0f;

            D2D1_RECT_F tr = D2D1::RectF(card.right - 172.0f, cy - 3.0f, card.right - 58.0f, cy + 3.0f);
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

            wchar_t valBuf[24] = {};
            if (row.isPercent) {
                std::swprintf(valBuf, ARRAYSIZE(valBuf), L"%d%%", static_cast<int>(std::round(val * 100.0f)));
            } else {
                std::swprintf(valBuf, ARRAYSIZE(valBuf), L"%d px", static_cast<int>(std::round(val)));
            }
            m_textBrush->SetOpacity(0.92f);
            D2D1_RECT_F valRect = D2D1::RectF(card.right - 52.0f, cy - 10.0f, card.right - 10.0f, cy + 10.0f);
            m_rt->DrawTextW(valBuf, static_cast<UINT32>(std::wcslen(valBuf)), m_pillFmt.Get(), valRect, m_textBrush.Get());
        } else {
            std::wstring pillText;
            if (row.kind == RowKind::CycleMonitor && m_settings) {
                if (m_monitors.empty()) {
                    pillText = L"Primary";
                } else {
                    int idx = std::clamp(m_settings->monitorIndex, 0, static_cast<int>(m_monitors.size()) - 1);
                    pillText = m_monitors[idx].label;
                }
            } else if (row.kind == RowKind::CycleTab && m_settings) {
                pillText = tabName(m_settings->defaultIdleTab);
            } else if (row.kind == RowKind::CycleTaskbar && m_settings) {
                pillText = taskbarModeName(m_settings->taskbarMode);
            } else if (row.kind == RowKind::CycleBeatStyle && m_settings) {
                pillText = beatStyleName(m_settings->beatGlowMode);
            } else if (row.kind == RowKind::CycleBeatReactivity && m_settings) {
                pillText = beatReactivityName(m_settings->beatGlowReactivity);
            } else if (row.kind == RowKind::CycleBeatColor && m_settings) {
                pillText = beatColorName(m_settings->beatGlowColorTheme);
            } else {
                pillText = L"Reset Now";
            }

            float pillW = (row.kind == RowKind::CycleMonitor) ? 168.0f : 114.0f;
            D2D1_RECT_F pill = D2D1::RectF(card.right - pillW - 12.0f, cy - 13.0f, card.right - 12.0f, cy + 13.0f);
            m_accentBrush->SetOpacity(row.kind == RowKind::ActionResetChikoo ? 0.20f : 0.24f);
            m_rt->FillRoundedRectangle(D2D1::RoundedRect(pill, 8.0f, 8.0f), m_accentBrush.Get());

            m_textBrush->SetOpacity(0.96f);
            m_rt->DrawTextW(pillText.c_str(), static_cast<UINT32>(pillText.size()),
                m_pillFmt.Get(), pill, m_textBrush.Get(), D2D1_DRAW_TEXT_OPTIONS_CLIP);
        }
    }

    HRESULT hr = m_rt->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        discardResources();
    }
}

void SettingsWindow::updateSliderAt(int rowIdx, float x) {
    if (!m_settings || rowIdx < 0 || rowIdx >= static_cast<int>(m_rows.size())) return;
    auto& row = m_rows[rowIdx];
    if (row.kind != RowKind::Slider || !row.floatTarget) return;

    float trackW = std::max(1.0f, row.sliderTrack.right - row.sliderTrack.left);
    float norm = std::clamp((x - row.sliderTrack.left) / trackW, 0.0f, 1.0f);
    *row.floatTarget = row.minVal + norm * (row.maxVal - row.minVal);

    if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void SettingsWindow::handleClick(float x, float y) {
    if (!m_settings) return;

    if (x < kSidebarW) {
        for (int i = 0; i < 4; ++i) {
            float top = 62.0f + i * 38.0f;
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

    for (size_t i = 0; i < m_rows.size(); ++i) {
        const auto& row = m_rows[i];
        if (!ptInRect(x, y, row.hitRect)) continue;

        if (row.kind == RowKind::Slider && row.floatTarget) {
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
        } else if (row.kind == RowKind::CycleTab) {
            m_settings->defaultIdleTab = (m_settings->defaultIdleTab + 1) % 4;
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
        } else if (row.kind == RowKind::CycleTaskbar) {
            m_settings->taskbarMode = (m_settings->taskbarMode + 1) % 4;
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
        } else if (row.kind == RowKind::ActionResetChikoo) {
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_CHIKOO_RESET_REQ, 0, 0);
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
    case WM_SIZE:
        if (m_rt) {
            m_rt->Resize(D2D1::SizeU(LOWORD(lParam), HIWORD(lParam)));
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        return 0;
    case WM_MOUSEMOVE: {
        float dpi = static_cast<float>(GetDpiForWindow(m_hwnd));
        float x = static_cast<float>(GET_X_LPARAM(lParam)) * 96.0f / dpi;
        float y = static_cast<float>(GET_Y_LPARAM(lParam)) * 96.0f / dpi;

        if (m_draggingSliderRow >= 0) {
            updateSliderAt(m_draggingSliderRow, x);
            return 0;
        }

        int nextHover = -1;
        for (size_t i = 0; i < m_rows.size(); ++i) {
            if (ptInRect(x, y, m_rows[i].hitRect)) {
                nextHover = static_cast<int>(i);
                break;
            }
        }
        if (nextHover != m_hoveredRow) {
            m_hoveredRow = nextHover;
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        float dpi = static_cast<float>(GetDpiForWindow(m_hwnd));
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
    case WM_DESTROY:
        discardResources();
        m_hwnd = nullptr;
        return 0;
    }
    return DefWindowProcW(m_hwnd, msg, wParam, lParam);
}