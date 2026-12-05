#include "tray.hpp"
#include <shellapi.h>
#include <cstring>
#include <cwchar>

TrayIcon::~TrayIcon() {
    remove();
    if (m_icon) {
        DestroyIcon(m_icon);
        m_icon = nullptr;
    }
}

HICON TrayIcon::createNotchIcon() {
    constexpr int size = 32;
    BITMAPV5HEADER bi = {};
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = size;
    bi.bV5Height = -size;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask   = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask  = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    void* bits = nullptr;
    HDC hdc = GetDC(nullptr);
    HBITMAP hColor = CreateDIBSection(hdc, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, hdc);

    if (!hColor || !bits) return LoadIconW(nullptr, IDI_APPLICATION);

    auto* pixels = static_cast<UINT32*>(bits);
    std::memset(pixels, 0, size * size * sizeof(UINT32));

    for (int y = 6; y < 22; ++y) {
        for (int x = 2; x < 30; ++x) {
            bool isCorner = (y >= 18 && (x <= 5 || x >= 26));
            if (isCorner) continue;

            bool isBorder = (y == 6 || y == 21 || x == 2 || x == 29);
            pixels[y * size + x] = isBorder ? 0xFFE0E0E0 : 0xFF141414;
        }
    }

    HBITMAP hMask = CreateBitmap(size, size, 1, 1, nullptr);
    ICONINFO ii = {};
    ii.fIcon = TRUE;
    ii.hbmMask = hMask;
    ii.hbmColor = hColor;

    HICON icon = CreateIconIndirect(&ii);
    DeleteObject(hColor);
    DeleteObject(hMask);

    return icon ? icon : LoadIconW(nullptr, IDI_APPLICATION);
}

bool TrayIcon::create(HWND hwnd) {
    m_hwnd = hwnd;
    if (!m_icon) {
        m_icon = createNotchIcon();
    }

    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd;
    nid.uID = 1;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_TRAYICON;
    nid.hIcon = m_icon;
    std::wcsncpy(nid.szTip, L"Viz-Notch", ARRAYSIZE(nid.szTip) - 1);

    m_added = Shell_NotifyIconW(NIM_ADD, &nid) != FALSE;
    return m_added;
}

void TrayIcon::remove() {
    if (!m_added || !m_hwnd) return;

    NOTIFYICONDATAW nid = {};
    nid.cbSize = sizeof(nid);
    nid.hWnd = m_hwnd;
    nid.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    m_added = false;
}

void TrayIcon::showContextMenu(HWND hwnd, bool autoHideEnabled, bool slimOnMaximized, bool manuallyHidden) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    AppendMenuW(menu, MF_STRING | (autoHideEnabled ? MF_CHECKED : MF_UNCHECKED),
                IDM_TOGGLE_AUTOHIDE, L"Auto-hide in Fullscreen");
    AppendMenuW(menu, MF_STRING | (slimOnMaximized ? MF_CHECKED : MF_UNCHECKED),
                IDM_TOGGLE_SLIM, L"Slit Mode for Maximized Apps");
    AppendMenuW(menu, MF_STRING | (manuallyHidden ? MF_CHECKED : MF_UNCHECKED),
                IDM_TOGGLE_HIDE, L"Hide Notch");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_OPEN_SETTINGS, L"Settings...");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, IDM_EXIT, L"Exit Viz-Notch");

    POINT pt;
    GetCursorPos(&pt);

    SetForegroundWindow(hwnd);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd, nullptr);
    PostMessageW(hwnd, WM_NULL, 0, 0);

    DestroyMenu(menu);
}