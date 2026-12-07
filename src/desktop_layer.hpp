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
#include "live_lyrics.hpp"
#include "system_telemetry.hpp"

constexpr UINT WM_DESKTOP_MEDIA_CMD = WM_APP + 23; // wParam: 0=Prev, 1=Play/Pause, 2=Next

enum class DesktopMode : int {
    Off = 0,
    Turntable = 1,
    AlbumSleeve = 2,
    AmbientAura = 3,
    EventHorizon = 4,
    SolarEclipse = 5,
    CelestialOrrery = 6
};

struct DesktopLayerRenderParams {
    DesktopMode mode = DesktopMode::Off;
    int colorTheme = 0;        // 0..11 (Album Art + 11 base & space themes)
    int cardStyle = 0;         // 0=Frosted Dark, 1=Tinted Glass, 2=Floating Minimal
    int position = 0;          // 0=Center, 1=Bottom-Left, 2=Bottom-Right, 3=Top-Left, 4=Top-Right
    float scale = 1.0f;        // 0.60 .. 1.40
    float opacity = 0.92f;     // 0.20 .. 1.00

    bool ambientBackdrop = true;
    bool audioReactive = true;
    bool showParticles = true;
    bool vinylDetails = true;
    bool showTrackInfo = true;
    bool hideWhenIdle = true;

    bool hasMedia = false;
    bool isPlaying = false;
    std::wstring title;
    std::wstring artist;
    std::wstring sourceApp;
    int64_t durationMs = 0;
    int64_t positionMs = 0;

    D2D1_COLOR_F albumAccent = D2D1::ColorF(0.28f, 0.72f, 1.00f, 1.0f);

    float energy = 0.0f;
    float bass = 0.0f;
    float beat = 0.0f;

    float animTime = 0.0f;
    float dt = 0.016f;
    bool forceHide = false;

    // Phase 3.2: Desktop Clock Overlay
    bool clockEnabled = false;
    ClockFaceStyle clockStyle = ClockFaceStyle::MinimalDigital;
    bool clock24Hour = false;
    bool clockShowSeconds = false;
    bool clockShowDate = true;
    int clockPosition = 0;     // 0=Top-Center, 1=Center, 2=Bottom-Left, 3=Bottom-Right, 4=Top-Right
    float clockScale = 1.0f;

    // Phase 3.3: Live Lyrics Mode
    bool liveLyricsMode = false;
    LiveLyricsStyle liveLyricsStyle = LiveLyricsStyle::Node;
    int liveLyricsColorTheme = 0;
    float liveLyricsScale = 1.0f;
    float liveLyricsOpacity = 0.95f;
    int liveLyricsOffsetMs = 0;
    bool liveLyricsBackdrop = true;
    LyricsSnapshot lyrics;

    // Phase 3.4: System Telemetry Widget
    bool telemetryEnabled = false;
    int telemetryPosition = 2; // 0=Top-Left, 1=Top-Right, 2=Bottom-Left, 3=Bottom-Right, 4=Top-Center
    float telemetryScale = 1.0f;
    TelemetrySnapshot telemetry;
};

class DesktopLayerOverlay {
public:
    bool initialize(HINSTANCE hInstance, HWND cmdHwnd, const RECT& monitorRect, float dpi);
    void setMonitorRect(const RECT& monitorRect, float dpi);
    void updateAlbumArt(const std::vector<uint8_t>& bytes, uint64_t version);
    void render(const DesktopLayerRenderParams& p);
    void shutdown();

    bool isVisible() const { return m_visible; }

private:
    struct Particle {
        float x = 0.0f;
        float y = 0.0f;
        float depth = 0.5f;
        float radius = 1.5f;
        float speedY = 0.008f;
        float driftPhase = 0.0f;
        float alpha = 0.4f;
        bool isBokeh = false;
    };

    struct alignas(16) CosmicCB {
        float resX, resY, time, scale;
        float centerX, centerY, opacity, backdrop;
        float bass, energy, beat, songProg;
        float c1R, c1G, c1B, details;
        float c2R, c2G, c2B, showStars;
        float c3R, c3G, c3B, playing;
    };

    static LRESULT CALLBACK sWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    void updateClickThrough(bool clickThrough);
    void pollMediaControlsHover();
    int hitTestMediaControl(float lx, float ly) const;

    bool createDeviceResources();
    bool createCosmicShaders();
    bool createSwapChain(UINT physW, UINT physH, float dpi);
    bool resizeSwapChain(UINT physW, UINT physH, float dpi);
    void initParticles();

    void resolvePalette(const DesktopLayerRenderParams& p,
                        D2D1_COLOR_F& outPrimary,
                        D2D1_COLOR_F& outSecondary,
                        D2D1_COLOR_F& outTertiary) const;

    D2D1_POINT_2F computeAnchor(int position, float widgetW, float widgetH) const;
    D2D1_POINT_2F computeClockAnchor(int pos) const;
    D2D1_POINT_2F computeTelemetryAnchor(int pos, float w, float h) const;

    void renderCosmicShaderPass(const DesktopLayerRenderParams& p,
                                D2D1_COLOR_F c1, D2D1_COLOR_F c2, D2D1_COLOR_F c3,
                                float anchorX, float anchorY, float masterAlpha);

    void drawAmbientAura(const DesktopLayerRenderParams& p,
                         D2D1_COLOR_F c1, D2D1_COLOR_F c2, D2D1_COLOR_F c3, float alpha);
    void drawParticles(D2D1_COLOR_F c1, D2D1_COLOR_F c2, D2D1_COLOR_F c3,
                       float animTime, float alpha, bool audioReactive);
    void drawVinylDisc(float cx, float cy, float radius, float angleDeg,
                       D2D1_COLOR_F accent, float alpha);
    void drawTonearm(float vcx, float vcy, float vRadius, float armProgress,
                     float engage, float alpha);
    void drawCardSurface(const D2D1_RECT_F& card, float radius, int cardStyle,
                         D2D1_COLOR_F accent, float alpha);
    void drawTrackBlock(const DesktopLayerRenderParams& p, const D2D1_RECT_F& area,
                        D2D1_COLOR_F accent, float scale, float alpha);
    void drawMediaControls(float centerX, float centerY, float scale,
                           D2D1_COLOR_F accent, bool isPlaying, float alpha);
    void drawCosmicTrackPlate(const DesktopLayerRenderParams& p, float cx, float topY,
                              D2D1_COLOR_F accent, float scale, float alpha);
    void drawTurntableMode(const DesktopLayerRenderParams& p, D2D1_COLOR_F primary, float alpha);
    void drawAlbumSleeveMode(const DesktopLayerRenderParams& p, D2D1_COLOR_F primary, float alpha);
    void drawTelemetryWidget(const DesktopLayerRenderParams& p, D2D1_COLOR_F c1, D2D1_COLOR_F c2, float alpha);

    HWND m_hwnd = nullptr;
    HWND m_cmdHwnd = nullptr;
    int m_winLeft = 0;
    int m_winTop = 0;
    UINT m_physW = 0;
    UINT m_physH = 0;
    float m_dpi = 96.0f;
    float m_logW = 1920.0f;
    float m_logH = 1080.0f;
    bool m_visible = false;

    // Milestone 3.4.2: Interactive desktop media controls state
    bool m_isClickThrough = true;
    bool m_controlsActive = false;
    int m_hoveredBtn = -1; // -1=None, 0=Prev, 1=Play/Pause, 2=Next
    int m_pressedBtn = -1;
    D2D1_RECT_F m_prevBtnRect{};
    D2D1_RECT_F m_playBtnRect{};
    D2D1_RECT_F m_nextBtnRect{};

    float m_visAlpha = 0.0f;
    float m_vinylAngleDeg = 0.0f;
    float m_vinylAngularVel = 0.0f;
    float m_tonearmEngage = 0.0f;
    float m_sleevePeek = 0.0f;
    float m_bassSmooth = 0.0f;
    float m_energySmooth = 0.0f;
    float m_beatShockwave = 0.0f;
    float m_particleDrift = 0.0f;
    float m_audioPeak = 0.15f;
    float m_prevBassNorm = 0.0f;
    float m_cpuSmooth = 0.0f;
    float m_ramSmooth = 0.0f;
    float m_gpuSmooth = 0.0f;

    D2D1_COLOR_F m_smoothPrimary   = D2D1::ColorF(0.32f, 0.28f, 0.92f, 1.0f);
    D2D1_COLOR_F m_smoothSecondary = D2D1::ColorF(0.12f, 0.78f, 0.96f, 1.0f);
    D2D1_COLOR_F m_smoothTertiary  = D2D1::ColorF(0.76f, 0.22f, 0.88f, 1.0f);

    std::vector<Particle> m_particles;
    uint64_t m_loadedArtVersion = 0;

    ClockFaceRenderer m_clock;
    LiveLyricsRenderer m_liveLyrics;

    Microsoft::WRL::ComPtr<ID3D11Device> m_d3dDevice;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_d3dContext;
    Microsoft::WRL::ComPtr<ID3D11RenderTargetView> m_rtv;
    Microsoft::WRL::ComPtr<ID3D11VertexShader> m_fullscreenVS;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> m_eventHorizonPS;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> m_solarEclipsePS;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> m_celestialOrreryPS;
    Microsoft::WRL::ComPtr<ID3D11Buffer> m_cosmicCB;

    Microsoft::WRL::ComPtr<IDXGIDevice> m_dxgiDevice;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> m_swapChain;

    Microsoft::WRL::ComPtr<ID2D1Factory1> m_d2dFactory;
    Microsoft::WRL::ComPtr<ID2D1Device> m_d2dDevice;
    Microsoft::WRL::ComPtr<ID2D1DeviceContext> m_d2dContext;
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> m_d2dTarget;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> m_albumArt;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> m_solidBrush;
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> m_roundStroke;

    Microsoft::WRL::ComPtr<IDWriteFactory> m_dwrite;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_titleFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_artistFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_metaFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_metaRightFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_telValFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_telLblFmt;

    Microsoft::WRL::ComPtr<IWICImagingFactory> m_wicFactory;

    Microsoft::WRL::ComPtr<IDCompositionDevice> m_dcompDevice;
    Microsoft::WRL::ComPtr<IDCompositionTarget> m_dcompTarget;
    Microsoft::WRL::ComPtr<IDCompositionVisual> m_dcompVisual;
};