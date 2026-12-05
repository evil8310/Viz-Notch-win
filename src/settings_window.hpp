#pragma once
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>
#include <string>
#include <vector>
#include "settings.hpp"
#include "monitors.hpp"

class SettingsWindow {
public:
    void open(HINSTANCE hInstance, HWND ownerHwnd, AppSettings* settings,
              const std::vector<MonitorEntry>& monitors);
    void refreshMonitors(const std::vector<MonitorEntry>& monitors);
    void close();

private:
    enum class RowKind { Toggle, CycleMonitor, CycleTab, CycleTaskbar, ActionResetChikoo };

    struct ControlRow {
        std::wstring title;
        std::wstring subtitle;
        RowKind kind = RowKind::Toggle;
        bool* boolTarget = nullptr;
        D2D1_RECT_F hitRect{};
    };

    static LRESULT CALLBACK sWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    bool ensureResources();
    void discardResources();
    void rebuildRows();
    void render();
    void handleClick(float x, float y);

    HWND m_hwnd = nullptr;
    HWND m_ownerHwnd = nullptr;
    AppSettings* m_settings = nullptr;
    std::vector<MonitorEntry> m_monitors;

    int m_category = 0; // 0 = General, 1 = Modules, 2 = HUDs & Privacy
    int m_hoveredRow = -1;
    std::vector<ControlRow> m_rows;

    Microsoft::WRL::ComPtr<ID2D1Factory> m_d2dFactory;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> m_rt;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> m_bgBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> m_cardBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> m_textBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> m_subBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> m_accentBrush;

    Microsoft::WRL::ComPtr<IDWriteFactory> m_dwrite;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_titleFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_labelFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_subFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_pillFmt;
};