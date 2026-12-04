#include "fullscreen.hpp"
#include <shellapi.h>
#include <dwmapi.h>
#include <cwchar>

namespace {
    bool isDesktopOrShellWindow(HWND hwnd) {
        if (hwnd == GetDesktopWindow() || hwnd == GetShellWindow()) return true;

        wchar_t className[64] = {};
        if (GetClassNameW(hwnd, className, ARRAYSIZE(className)) == 0) return false;

        return (std::wcscmp(className, L"Progman") == 0 ||
                std::wcscmp(className, L"WorkerW") == 0 ||
                std::wcscmp(className, L"Shell_TrayWnd") == 0 ||
                std::wcscmp(className, L"Shell_SecondaryTrayWnd") == 0);
    }

    bool getWindowBounds(HWND hwnd, RECT& rc) {
        if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &rc, sizeof(rc)))) {
            return true;
        }
        return GetWindowRect(hwnd, &rc) != FALSE;
    }
}

bool isFullscreenAppActive(HMONITOR notchMonitor, HWND selfHwnd) {
    // 1. Exclusive D3D games and presentation mode
    QUERY_USER_NOTIFICATION_STATE state = QUNS_ACCEPTS_NOTIFICATIONS;
    if (SUCCEEDED(SHQueryUserNotificationState(&state))) {
        if (state == QUNS_RUNNING_D3D_FULL_SCREEN || state == QUNS_PRESENTATION_MODE) {
            return true;
        }
    }

    // 2. Borderless fullscreen games, F11 browsers, and fullscreen video
    HWND fg = GetForegroundWindow();
    if (!fg || fg == selfHwnd || !IsWindowVisible(fg) || IsIconic(fg)) {
        return false;
    }
    if (isDesktopOrShellWindow(fg)) {
        return false;
    }

    HMONITOR fgMonitor = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
    if (fgMonitor != notchMonitor) {
        return false;
    }

    MONITORINFO mi = { sizeof(mi) };
    if (!GetMonitorInfoW(fgMonitor, &mi)) {
        return false;
    }

    RECT rc = {};
    if (!getWindowBounds(fg, rc)) return false;

    return (rc.left <= mi.rcMonitor.left &&
            rc.top <= mi.rcMonitor.top &&
            rc.right >= mi.rcMonitor.right &&
            rc.bottom >= mi.rcMonitor.bottom);
}

bool isMaximizedOrTopOverlapActive(HMONITOR notchMonitor, HWND selfHwnd) {
    HWND fg = GetForegroundWindow();
    if (!fg || fg == selfHwnd || !IsWindowVisible(fg) || IsIconic(fg)) {
        return false;
    }
    if (isDesktopOrShellWindow(fg)) {
        return false;
    }

    HMONITOR fgMonitor = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
    if (fgMonitor != notchMonitor) {
        return false;
    }

    // Any maximized window on the notch's monitor
    if (IsZoomed(fg)) {
        return true;
    }

    // Also catch non-maximized windows snapped flush against the top-center notch area
    MONITORINFO mi = { sizeof(mi) };
    RECT rc = {};
    if (!GetMonitorInfoW(fgMonitor, &mi) || !getWindowBounds(fg, rc)) {
        return false;
    }

    LONG monCenterX = (mi.rcMonitor.left + mi.rcMonitor.right) / 2;
    bool touchesTop = rc.top <= mi.rcMonitor.top + 6;
    bool overlapsNotchX = (rc.left < monCenterX + 120) && (rc.right > monCenterX - 120);

    return touchesTop && overlapsNotchX;
}