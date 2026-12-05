#pragma once
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <d2d1_1.h>
#include <dcomp.h>
#include <wrl/client.h>

enum class BeatGlowStyle : int {
    Off = 0,
    AmbientPulse = 1,
    NeonRunner = 2,
    LiquidFlow = 3,
    DualComet = 4,
    PrismWave = 5
};

struct NotchOutlineParams {
    bool visible = false;
    float centerX = 0.0f;     // Physical px relative to monitor left
    float width = 0.0f;       // Physical px
    float height = 0.0f;      // Physical px
    float earRadius = 0.0f;   // Physical px
    float bottomRadius = 0.0f;// Physical px
    float offsetY = 0.0f;     // Physical px
};

struct BeatGlowRenderParams {
    BeatGlowStyle style = BeatGlowStyle::Off;
    float reactivity = 0.85f;      // 0.50 .. 1.45
    float thicknessPx = 10.0f;     // 2.0 .. 28.0
    float opacity = 0.85f;         // 0.15 .. 1.0
    int colorTheme = 0;            // 0=Album, 1=Cyber, 2=Sunset, 3=Emerald, 4=Rainbow
    bool outlineNotch = true;

    float energy = 0.0f;
    float bass = 0.0f;
    float beat = 0.0f;

    D2D1_COLOR_F albumAccent = D2D1::ColorF(0.24f, 0.84f, 0.56f, 1.0f);
    bool hasMedia = false;
    float animTime = 0.0f;
    float dt = 0.016f;
    bool forceHide = false;

    NotchOutlineParams notch;
    HWND notchHwnd = nullptr;
};

class BeatGlowOverlay {
public:
    bool initialize(HINSTANCE hInstance, const RECT& monitorRect);
    void setMonitorRect(const RECT& monitorRect);
    void render(const BeatGlowRenderParams& p);
    void shutdown();

    bool isVisible() const { return m_visible; }

private:
    bool createDeviceResources();
    bool createSwapChain(UINT physW, UINT physH);
    bool resizeSwapChain(UINT physW, UINT physH);

    Microsoft::WRL::ComPtr<ID2D1PathGeometry> buildPerimeterPath(
        const NotchOutlineParams& notch, bool outlineNotch, float inset);
    void resolveThemeColors(const BeatGlowRenderParams& p,
                            D2D1_COLOR_F& outPrimary, D2D1_COLOR_F& outSecondary) const;
    void strokeLayeredBloom(ID2D1Geometry* path, ID2D1Brush* brush,
                            float coreW, float baseAlpha, ID2D1StrokeStyle* style);

    HWND m_hwnd = nullptr;
    UINT m_width = 0;
    UINT m_height = 0;
    bool m_visible = false;

    float m_energySmooth = 0.0f;
    float m_bassSmooth = 0.0f;
    float m_beatSmooth = 0.0f;
    float m_visAlpha = 0.0f;
    float m_travelPhase = 0.0f; // Continuous 0..1 normalized perimeter phase
    float m_flowAngle = 0.0f;   // Continuous radians for fluid gradient swirl

    Microsoft::WRL::ComPtr<ID3D11Device> m_d3dDevice;
    Microsoft::WRL::ComPtr<IDXGIDevice> m_dxgiDevice;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> m_swapChain;

    Microsoft::WRL::ComPtr<ID2D1Factory1> m_d2dFactory;
    Microsoft::WRL::ComPtr<ID2D1Device> m_d2dDevice;
    Microsoft::WRL::ComPtr<ID2D1DeviceContext> m_d2dContext;
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> m_d2dTarget;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> m_solidBrush;
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> m_roundJoinStyle;

    Microsoft::WRL::ComPtr<IDCompositionDevice> m_dcompDevice;
    Microsoft::WRL::ComPtr<IDCompositionTarget> m_dcompTarget;
    Microsoft::WRL::ComPtr<IDCompositionVisual> m_dcompVisual;
};