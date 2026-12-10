#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "tray.hpp"
#include "resource.h"
#include <cwchar>

namespace {
    HICON loadTrayIcon() {
        HINSTANCE hInst = GetModuleHandleW(nullptr);
        int iconW = GetSystemMetrics(SM_CXSMICON);
        int iconH = GetSystemMetrics(SM_CYSMICON);

        HICON icon = static_cast<HICON>(LoadImageW(
            hInst,
            MAKEINTRESOURCEW(IDI_TRAY_ICON),
            IMAGE_ICON,
            iconW,
            iconH,
            LR_SHARED));

        if (!icon) {
            icon = static_cast<HICON>(LoadImageW(
                hInst,
                MAKEINTRESOURCEW(IDI_APP_ICON),
                IMAGE_ICON,
                iconW,
                iconH,
                LR_SHARED));
        }

        if (!icon) {
            icon = LoadIconW(nullptr, IDI_APPLICATION);
        }

        return icon;
    }
}

bool TrayIcon::create(HWND hwnd) {
    if (!hwnd) return false;

    m_nid = {};
    m_nid.cbSize = sizeof(NOTIFYICONDATAW);
    m_nid.hWnd = hwnd;
    m_nid.uID = 1;
    m_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    m_nid.uCallbackMessage = WM_TRAYICON;
    m_nid.hIcon = loadTrayIcon();
    wcscpy_s(m_nid.szTip, L"Viz-Notch");

    if (Shell_NotifyIconW(NIM_ADD, &m_nid) || Shell_NotifyIconW(NIM_MODIFY, &m_nid)) {
        m_created = true;
        return true;
    }
    return false;
}

void TrayIcon::remove() {
    if (m_created) {
        Shell_NotifyIconW(NIM_DELETE, &m_nid);
        m_created = false;
    }
}

void TrayIcon::showContextMenu(HWND hwnd, bool autoHideFullscreen, bool slimOnMaximized, bool manuallyHidden) {
    if (!hwnd) return;

    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    AppendMenuW(hMenu, MF_STRING, IDM_OPEN_SETTINGS, L"Settings...");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING | (autoHideFullscreen ? MF_CHECKED : MF_UNCHECKED),
                IDM_TOGGLE_AUTOHIDE, L"Auto-Hide in Fullscreen");
    AppendMenuW(hMenu, MF_STRING | (slimOnMaximized ? MF_CHECKED : MF_UNCHECKED),
                IDM_TOGGLE_SLIM, L"Slim Slit on Maximized");
    AppendMenuW(hMenu, MF_STRING | (manuallyHidden ? MF_CHECKED : MF_UNCHECKED),
                IDM_TOGGLE_HIDE, L"Hide Notch");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, IDM_EXIT, L"Exit Viz-Notch");

    POINT pt = {};
    GetCursorPos(&pt);

    SetForegroundWindow(hwnd);
    TrackPopupMenu(hMenu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd, nullptr);
    PostMessageW(hwnd, WM_NULL, 0, 0);

    DestroyMenu(hMenu);
}