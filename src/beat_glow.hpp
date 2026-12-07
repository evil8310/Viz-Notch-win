#pragma once
#include <windows.h>
#include <d2d1_1.h>
#include <dcomp.h>
#include <dxgi1_2.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <cstdint>

enum class BeatGlowStyle : int {
    Off          = 0,
    AmbientPulse = 1,
    NeonRunner   = 2,
    LiquidFlow   = 3,
    DualComet    = 4,
    PrismWave    = 5
};

struct NotchOutlineParams {
    bool visible = false;
    float centerX = 0.0f;
    float width = 204.0f;
    float height = 40.0f;
    float earRadius = 11.0f;
    float bottomRadius = 17.0f;
    float offsetY = 0.0f;
};

struct BeatGlowRenderParams {
    BeatGlowStyle style = BeatGlowStyle::Off;
    float reactivity = 0.88f;     // ~0.55 .. 1.48
    float thicknessPx = 10.0f;    // 2 .. 28 px
    float opacity = 0.85f;        // 0.15 .. 1.0
    int colorTheme = 0;           // 0 = Album Art, 1 = Cyber Neon, 2 = Sunset, 3 = Emerald, 4 = Rainbow
    bool outlineNotch = true;

    float energy = 0.0f;
    float bass = 0.0f;
    float beat = 0.0f;

    D2D1_COLOR_F albumAccent = D2D1::ColorF(0.28f, 0.72f, 1.00f, 1.0f);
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
    struct alignas(16) BeatGlowCB {
        float resX, resY, time, styleId;
        float notchCx, notchHalfW, notchBotY, traceNotch;
        float earR, botR, thicknessPx, opacity;
        float runnerPos, energy, bass, beat;
        float colAR, colAG, colAB, reactScale;
        float colBR, colBG, colBB, beatWave;
        float colCR, colCG, colCB, padC;
    };

    bool createDeviceResources();
    bool createShaders();
    bool createSwapChain(UINT width, UINT height);
    bool resizeSwapChain(UINT width, UINT height);

    void resolveColors(const BeatGlowRenderParams& p,
                       D2D1_COLOR_F& outA, D2D1_COLOR_F& outB, D2D1_COLOR_F& outC,
                       float phase) const;

    HWND m_hwnd = nullptr;
    UINT m_width = 0;
    UINT m_height = 0;
    bool m_visible = false;

    float m_visAlpha = 0.0f;

    // Independent adaptive baselines & peaks for reliable beat detection at any volume
    float m_bassAvg = 0.02f;
    float m_energyAvg = 0.02f;
    float m_bassPeak = 0.06f;
    float m_energyPeak = 0.06f;
    float m_prevBass = 0.0f;

    float m_energySmooth = 0.0f;
    float m_bassSmooth = 0.0f;
    float m_beatPunch = 0.0f;
    float m_beatWave = 0.0f;
    float m_beatCooldown = 0.0f;

    float m_thickSmooth = 10.0f;
    float m_runnerVel = 0.06f;
    double m_runnerPos = 0.0;

    Microsoft::WRL::ComPtr<ID3D11Device> m_d3dDevice;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_d3dContext;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> m_rtv;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> m_vs;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> m_ps;
    Microsoft::WRL::ComPtr<ID3D11Buffer> m_cb;

    Microsoft::WRL::ComPtr<IDXGIDevice> m_dxgiDevice;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> m_swapChain;

    Microsoft::WRL::ComPtr<IDCompositionDevice> m_dcompDevice;
    Microsoft::WRL::ComPtr<IDCompositionTarget> m_dcompTarget;
    Microsoft::WRL::ComPtr<IDCompositionVisual> m_dcompVisual;
};