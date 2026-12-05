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
#include <cwchar>

namespace {
    constexpr wchar_t kSettingsClassName[] = L"WinNotchSettingsWindowClass";
    constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;
    constexpr float kSidebarW = 148.0f;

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
}

void SettingsWindow::open(HINSTANCE hInstance, HWND ownerHwnd, AppSettings* settings,
                          const std::vector<MonitorEntry>& monitors) {
    m_ownerHwnd = ownerHwnd;
    m_settings = settings;
    m_monitors = monitors;

    if (!hInstance) {
        hInstance = GetModuleHandleW(nullptr);
    }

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
        if (!RegisterClassExW(&wc)) {
            return;
        }
    }

    float dpi = static_cast<float>(GetDpiForSystem());
    int winW = static_cast<int>(std::round(590.0f * dpi / 96.0f));
    int winH = static_cast<int>(std::round(540.0f * dpi / 96.0f));

    RECT workArea = {};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
    int left = workArea.left + ((workArea.right - workArea.left) - winW) / 2;
    int top  = workArea.top  + ((workArea.bottom - workArea.top) - winH) / 2;

    m_hwnd = CreateWindowExW(
        WS_EX_APPWINDOW, kSettingsClassName, L"WinNotch Settings",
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

    if (m_category == 0) {
        m_rows.push_back({ L"Display Monitor", L"Choose which screen hosts WinNotch", RowKind::CycleMonitor, nullptr });
        m_rows.push_back({ L"Default Idle Tab", L"Tab opened when expanding with no media", RowKind::CycleTab, nullptr });
        m_rows.push_back({ L"Start with Windows", L"Launch WinNotch automatically on sign-in", RowKind::Toggle, &m_settings->startWithWindows });
        m_rows.push_back({ L"Auto-Hide in Fullscreen", L"Hide the notch during fullscreen video or games", RowKind::Toggle, &m_settings->autoHideFullscreen });
        m_rows.push_back({ L"Slim Slit on Maximized", L"Shrink to hover slit over maximized windows", RowKind::Toggle, &m_settings->slimOnMaximized });
        m_rows.push_back({ L"Scroll Wheel Volume", L"Adjust system volume by scrolling on the notch", RowKind::Toggle, &m_settings->scrollVolume });
        m_rows.push_back({ L"Swipe Tab Switching", L"Drag or Shift+Scroll to switch expanded tabs", RowKind::Toggle, &m_settings->swipeTabs });
        m_rows.push_back({ L"See-Through Taskbar", L"Clear, blurred, or tinted with the album cover", RowKind::CycleTaskbar, nullptr });
    } else if (m_category == 1) {
        m_rows.push_back({ L"Weather Forecast", L"Fetch current weather and next 6 hours", RowKind::Toggle, &m_settings->enableWeather });
        m_rows.push_back({ L"Idle Pill Weather", L"Show temperature icon in the idle notch", RowKind::Toggle, &m_settings->showIdleWeather });
        m_rows.push_back({ L"Use Fahrenheit (\x00B0" L"F)", L"Display temperatures in \x00B0" L"F instead of \x00B0" L"C", RowKind::Toggle, &m_settings->useFahrenheit });
        m_rows.push_back({ L"Per-App Sound Mixer", L"Show individual app volume controls", RowKind::Toggle, &m_settings->enableMixer });
        m_rows.push_back({ L"Chikoo Typing Tracker", L"Monitor live WPM via Windows Raw Input", RowKind::Toggle, &m_settings->enableChikoo });
        m_rows.push_back({ L"Chikoo Satellite Bubble", L"Pop out circular WPM badge beside the notch", RowKind::Toggle, &m_settings->showChikooBubble });
        m_rows.push_back({ L"Reset Chikoo Stats", L"Clear session peak WPM and total keystrokes", RowKind::ActionResetChikoo, nullptr });
    } else {
        m_rows.push_back({ L"Volume HUD", L"Show animated volume bar on volume changes", RowKind::Toggle, &m_settings->enableVolumeHud });
        m_rows.push_back({ L"Battery HUD & Badge", L"Show charging, low, and critical battery alerts", RowKind::Toggle, &m_settings->enableBatteryHud });
        m_rows.push_back({ L"Audio Device Toast", L"Show popup when headphones or earbuds connect", RowKind::Toggle, &m_settings->enableDeviceHud });
        m_rows.push_back({ L"Microphone Indicator", L"Show orange indicator while an app uses the mic", RowKind::Toggle, &m_settings->enableMicIndicator });
        m_rows.push_back({ L"Camera Indicator", L"Show green indicator while an app uses the camera", RowKind::Toggle, &m_settings->enableCamIndicator });
    }
}

void SettingsWindow::render() {
    if (!ensureResources()) return;

    D2D1_SIZE_F sz = m_rt->GetSize();
    m_rt->BeginDraw();
    m_rt->Clear(D2D1::ColorF(0.06f, 0.065f, 0.075f, 1.0f));

    // Left sidebar background
    D2D1_RECT_F sideBg = D2D1::RectF(0.0f, 0.0f, kSidebarW, sz.height);
    m_rt->FillRectangle(sideBg, m_bgBrush.Get());

    // Sidebar title
    m_textBrush->SetOpacity(0.95f);
    D2D1_RECT_F brandRect = D2D1::RectF(18.0f, 18.0f, kSidebarW - 12.0f, 44.0f);
    m_rt->DrawTextW(L"WinNotch", 8, m_titleFmt.Get(), brandRect, m_textBrush.Get());

    const wchar_t* cats[3] = { L"General", L"Modules", L"HUDs & Privacy" };
    for (int i = 0; i < 3; ++i) {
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

    // Content header
    const float contentX = kSidebarW + 20.0f;
    const float contentR = sz.width - 20.0f;
    D2D1_RECT_F hdr = D2D1::RectF(contentX, 18.0f, contentR, 44.0f);
    m_textBrush->SetOpacity(1.0f);
    m_rt->DrawTextW(cats[m_category], static_cast<UINT32>(std::wcslen(cats[m_category])),
        m_titleFmt.Get(), hdr, m_textBrush.Get());

    // Rows
    const float startY = 56.0f;
    const float rowH = 50.0f;
    const float gap = 6.0f;

    for (size_t i = 0; i < m_rows.size(); ++i) {
        auto& row = m_rows[i];
        float top = startY + static_cast<float>(i) * (rowH + gap);
        D2D1_RECT_F card = D2D1::RectF(contentX, top, contentR, top + rowH);
        row.hitRect = card;

        m_cardBrush->SetOpacity(static_cast<int>(i) == m_hoveredRow ? 1.0f : 0.72f);
        m_rt->FillRoundedRectangle(D2D1::RoundedRect(card, 10.0f, 10.0f), m_cardBrush.Get());

        // Labels
        m_textBrush->SetOpacity(0.96f);
        D2D1_RECT_F tRect = D2D1::RectF(card.left + 14.0f, card.top + 8.0f, card.right - 160.0f, card.top + 26.0f);
        m_rt->DrawTextW(row.title.c_str(), static_cast<UINT32>(row.title.size()), m_labelFmt.Get(), tRect, m_textBrush.Get());

        m_subBrush->SetOpacity(0.85f);
        D2D1_RECT_F sRect = D2D1::RectF(card.left + 14.0f, card.top + 26.0f, card.right - 160.0f, card.bottom - 4.0f);
        m_rt->DrawTextW(row.subtitle.c_str(), static_cast<UINT32>(row.subtitle.size()), m_subFmt.Get(), sRect, m_subBrush.Get());

        // Right-side control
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
            }
            else {
                pillText = L"Reset Now";
            }

            float pillW = (row.kind == RowKind::CycleMonitor) ? 168.0f : 94.0f;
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

void SettingsWindow::handleClick(float x, float y) {
    if (!m_settings) return;

    // Sidebar clicks
    if (x < kSidebarW) {
        for (int i = 0; i < 3; ++i) {
            float top = 62.0f + i * 38.0f;
            if (y >= top && y <= top + 32.0f) {
                if (m_category != i) {
                    m_category = i;
                    m_hoveredRow = -1;
                    rebuildRows();
                    InvalidateRect(m_hwnd, nullptr, FALSE);
                }
                return;
            }
        }
        return;
    }

    // Row clicks
    for (const auto& row : m_rows) {
        if (!ptInRect(x, y, row.hitRect)) continue;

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
        } else if (row.kind == RowKind::CycleTaskbar) {
            m_settings->taskbarMode = (m_settings->taskbarMode + 1) % 4;
            SettingsStore::save(*m_settings);
            if (m_ownerHwnd) PostMessageW(m_ownerHwnd, WM_SETTINGS_CHANGED, 0, 0);
            }
        
        else if (row.kind == RowKind::CycleTab) {
            m_settings->defaultIdleTab = (m_settings->defaultIdleTab + 1) % 4;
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
    case WM_DESTROY:
        discardResources();
        m_hwnd = nullptr;
        return 0;
    }
    return DefWindowProcW(m_hwnd, msg, wParam, lParam);
}