#pragma once
#include <windows.h>
#include <shellapi.h>

constexpr UINT WM_TRAYICON = WM_APP + 1;

constexpr UINT IDM_OPEN_SETTINGS   = 1001;
constexpr UINT IDM_TOGGLE_AUTOHIDE = 1002;
constexpr UINT IDM_TOGGLE_SLIM     = 1003;
constexpr UINT IDM_TOGGLE_HIDE     = 1004;
constexpr UINT IDM_EXIT            = 1005;

class TrayIcon {
public:
    bool create(HWND hwnd);
    void remove();
    void showContextMenu(HWND hwnd, bool autoHideFullscreen, bool slimOnMaximized, bool manuallyHidden);

private:
    NOTIFYICONDATAW m_nid{};
    bool m_created = false;
};