#pragma once
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <d2d1_1.h>
#include <dcomp.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <cstdint>
#include <string>
#include <vector>
#include "clock_faces.hpp"

struct AmbientLockRenderParams {
    ClockFaceStyle clockStyle = ClockFaceStyle::MinimalDigital;
    bool use24Hour = false;
    bool showSeconds = false;
    bool showDate = true;
    float clockScale = 1.15f;
    bool burnInShift = true;
    bool showMedia = true;

    int colorTheme = 0; // Same 0..11 theme index as Desktop Layer
    D2D1_COLOR_F albumAccent = D2D1::ColorF(0.28f, 0.72f, 1.00f, 1.0f);

    bool hasMedia = false;
    bool isPlaying = false;
    std::wstring title;
    std::wstring artist;
    int64_t durationMs = 0;
    int64_t positionMs = 0;

    bool hasWeather = false;
    std::wstring weatherLabel; // e.g., "24°C Clear"

    bool hasBattery = false;
    int batteryPercent = 100;
    bool batteryCharging = false;

    float animTime = 0.0f;
    float dt = 0.016f;
};

class AmbientLockOverlay {
public:
    bool initialize(HINSTANCE hInstance, const RECT& monitorRect, float dpi);
    void setMonitorRect(const RECT& monitorRect, float dpi);
    void updateAlbumArt(const std::vector<uint8_t>& bytes, uint64_t version);

    void activate();
    void dismiss();
    bool isActive() const { return m_active || m_fadeAlpha > 0.005f; }
    bool isFullyDismissed() const { return !m_active && m_fadeAlpha <= 0.005f; }

    void render(const AmbientLockRenderParams& p);
    void shutdown();

private:
    static LRESULT CALLBACK sWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    bool createDeviceResources();
    bool createSwapChain(UINT physW, UINT physH, float dpi);
    bool resizeSwapChain(UINT physW, UINT physH, float dpi);
    void resolveThemeColors(const AmbientLockRenderParams& p,
                            D2D1_COLOR_F& c1, D2D1_COLOR_F& c2) const;

    HWND m_hwnd = nullptr;
    UINT m_physW = 0;
    UINT m_physH = 0;
    float m_dpi = 96.0f;
    float m_logW = 1920.0f;
    float m_logH = 1080.0f;

    bool m_active = false;
    bool m_visible = false;
    float m_fadeAlpha = 0.0f;
    POINT m_activateCursor = { 0, 0 };
    uint64_t m_activatedTickMs = 0;
    uint64_t m_loadedArtVersion = 0;

    ClockFaceRenderer m_clock;

    Microsoft::WRL::ComPtr<ID3D11Device> m_d3dDevice;
    Microsoft::WRL::ComPtr<IDXGIDevice> m_dxgiDevice;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> m_swapChain;

    Microsoft::WRL::ComPtr<ID2D1Factory1> m_d2dFactory;
    Microsoft::WRL::ComPtr<ID2D1Device> m_d2dDevice;
    Microsoft::WRL::ComPtr<ID2D1DeviceContext> m_d2dContext;
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> m_d2dTarget;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> m_albumArt;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> m_brush;

    Microsoft::WRL::ComPtr<IDWriteFactory> m_dwrite;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_titleFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_subFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_hintFmt;

    Microsoft::WRL::ComPtr<IWICImagingFactory> m_wicFactory;

    Microsoft::WRL::ComPtr<IDCompositionDevice> m_dcompDevice;
    Microsoft::WRL::ComPtr<IDCompositionTarget> m_dcompTarget;
    Microsoft::WRL::ComPtr<IDCompositionVisual> m_dcompVisual;
};