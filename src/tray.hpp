#pragma once
#include <windows.h>

constexpr UINT WM_TRAYICON = WM_APP + 1;
constexpr UINT IDM_OPEN_SETTINGS = 1005;

enum TrayMenuId : UINT {
    IDM_TOGGLE_AUTOHIDE = 1001,
    IDM_TOGGLE_SLIM     = 1002,
    IDM_TOGGLE_HIDE     = 1003,
    IDM_EXIT            = 1004
};

class TrayIcon {
public:
    ~TrayIcon();

    bool create(HWND hwnd);
    void remove();
    void showContextMenu(HWND hwnd, bool autoHideEnabled, bool slimOnMaximized, bool manuallyHidden);

private:
    HICON createNotchIcon();

    HWND m_hwnd = nullptr;
    HICON m_icon = nullptr;
    bool m_added = false;
};