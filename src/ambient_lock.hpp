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

enum class LockBackdropMode : int {
    OledBlack   = 0,
    AmbientAura = 1,
    AlbumWash   = 2,
    LiveLyrics  = 3
};

enum class LockLayoutPreset : int {
    ClassicCenter  = 0,
    EditorialSplit = 1,
    MinimalCorner  = 2
};

struct AmbientLockRenderParams {
    ClockFaceStyle clockStyle = ClockFaceStyle::MinimalDigital;
    bool use24Hour = false;
    bool showSeconds = false;
    bool showDate = true;
    float clockScale = 1.15f;
    bool burnInShift = true;

    // Phase 3.4.7: Multi-option Lockscreen Desktop Layer
    LockBackdropMode backdropMode = LockBackdropMode::AmbientAura;
    LockLayoutPreset layoutPreset = LockLayoutPreset::ClassicCenter;
    bool showMedia = true;
    bool showTelemetry = true;
    bool interactiveMode = true;

    int colorTheme = 0;
    D2D1_COLOR_F albumAccent = D2D1::ColorF(0.28f, 0.72f, 1.00f, 1.0f);

    bool hasMedia = false;
    bool isPlaying = false;
    std::wstring title;
    std::wstring artist;
    int64_t durationMs = 0;
    int64_t positionMs = 0;

    // Live Lyrics backdrop data
    LiveLyricsStyle lyricsStyle = LiveLyricsStyle::Node;
    int lyricsColorTheme = 0;
    float lyricsScale = 1.0f;
    int lyricsOffsetMs = 0;
    LyricsSnapshot lyrics;

    // Compact Telemetry Strip data
    TelemetrySnapshot telemetry;

    // Status pills
    bool hasWeather = false;
    std::wstring weatherLabel;
    bool hasBattery = false;
    int batteryPercent = 100;
    bool batteryCharging = false;

    float animTime = 0.0f;
    float dt = 0.016f;
};

class AmbientLockOverlay {
public:
    bool initialize(HINSTANCE hInstance, HWND ownerHwnd, const RECT& monitorRect, float dpi);
    void setMonitorRect(const RECT& monitorRect, float dpi);
    void updateAlbumArt(const std::vector<uint8_t>& bytes, uint64_t version);

    void activate();
    void dismiss();
    bool isActive() const { return m_active || m_fadeAlpha > 0.005f; }

    void render(const AmbientLockRenderParams& p);
    void shutdown();

    static const wchar_t* backdropName(int index);
    static const wchar_t* layoutName(int index);

private:
    enum class LockButton { None, Prev, PlayPause, Next, Unlock };

    struct DustStar {
        float x = 0.0f;
        float y = 0.0f;
        float r = 1.2f;
        float speed = 0.008f;
        float phase = 0.0f;
        float alpha = 0.4f;
    };

    static LRESULT CALLBACK sWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    bool createDeviceResources();
    bool createSwapChain(UINT physW, UINT physH, float dpi);
    bool resizeSwapChain(UINT physW, UINT physH, float dpi);
    void initDustStars();

    void resolvePalette(const AmbientLockRenderParams& p,
                        D2D1_COLOR_F& outPrimary,
                        D2D1_COLOR_F& outSecondary) const;
    void drawBackdrop(const AmbientLockRenderParams& p,
                      D2D1_COLOR_F c1, D2D1_COLOR_F c2, float alpha);
    void drawMediaCard(const AmbientLockRenderParams& p,
                       const D2D1_RECT_F& card, D2D1_COLOR_F accent, float alpha);
    void drawTelemetryPill(const AmbientLockRenderParams& p,
                           float cx, float cy, D2D1_COLOR_F accent, float alpha);
    void drawStatusRow(const AmbientLockRenderParams& p,
                       float cx, float cy, D2D1_COLOR_F accent, float alpha);
    void drawUnlockPill(float cx, float cy, float alpha);

    LockButton hitTestButton(float lx, float ly) const;

    HWND m_hwnd = nullptr;
    HWND m_ownerHwnd = nullptr;
    UINT m_physW = 0;
    UINT m_physH = 0;
    float m_dpi = 96.0f;
    float m_logW = 1920.0f;
    float m_logH = 1080.0f;

    bool m_active = false;
    bool m_visible = false;
    bool m_interactive = true;
    float m_fadeAlpha = 0.0f;

    LockButton m_hoveredBtn = LockButton::None;
    D2D1_RECT_F m_btnPrev{};
    D2D1_RECT_F m_btnPlay{};
    D2D1_RECT_F m_btnNext{};
    D2D1_RECT_F m_btnUnlock{};

    uint64_t m_loadedArtVersion = 0;
    std::vector<DustStar> m_stars;

    ClockFaceRenderer m_clock;
    LiveLyricsRenderer m_liveLyrics;

    Microsoft::WRL::ComPtr<ID3D11Device> m_d3dDevice;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> m_d3dContext;
    Microsoft::WRL::ComPtr<IDXGIDevice> m_dxgiDevice;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> m_swapChain;

    Microsoft::WRL::ComPtr<ID2D1Factory1> m_d2dFactory;
    Microsoft::WRL::ComPtr<ID2D1Device> m_d2dDevice;
    Microsoft::WRL::ComPtr<ID2D1DeviceContext> m_d2dContext;
    Microsoft::WRL::ComPtr<ID2D1Bitmap1> m_d2dTarget;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> m_albumArt;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> m_brush;
    Microsoft::WRL::ComPtr<ID2D1StrokeStyle> m_roundStroke;

    Microsoft::WRL::ComPtr<IDWriteFactory> m_dwrite;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_titleFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_artistFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_pillFmt;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> m_smallFmt;

    Microsoft::WRL::ComPtr<IWICImagingFactory> m_wicFactory;

    Microsoft::WRL::ComPtr<IDCompositionDevice> m_dcompDevice;
    Microsoft::WRL::ComPtr<IDCompositionTarget> m_dcompTarget;
    Microsoft::WRL::ComPtr<IDCompositionVisual> m_dcompVisual;
};