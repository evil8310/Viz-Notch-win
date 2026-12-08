#pragma once
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <d2d1_1.h>
#include <dwrite.h>
#include <dcomp.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <cstdint>
#include <string>
#include <vector>

#include "audio_status.hpp"
#include "weather.hpp"
#include "app_mixer.hpp"
#include "chikoo.hpp"
#include "pomodoro.hpp"
#include "clipboard_history.hpp"
#include "calendar_service.hpp"

using Microsoft::WRL::ComPtr;

enum class MediaButton {
    None,
    Previous,
    PlayPause,
    Next,
    SwitchSession,
    SeekBar
};

enum class PomodoroButton {
    None,
    StartPause,
    Reset,
    Skip,
    Preset,
    ToggleMode,
    Minus5,
    Minus1,
    Plus1,
    Plus5
};

enum class ClipboardAction {
    None,
    CopyItem,
    PinItem,
    DeleteItem,
    ClearUnpinned
};

enum class CalendarAction {
    None,
    OpenFolder,
    JoinMeeting
};

struct NotchVisualState {
    float width = 204.0f;
    float height = 40.0f;
    float bottomRadius = 17.0f;
    float earRadius = 11.0f;
    float borderOpacity = 0.08f;
    float offsetY = 0.0f;

    bool hasMedia = false;
    bool isPlaying = false;
    std::wstring title;
    std::wstring artist;
    std::wstring sourceApp;

    int64_t durationMs = 0;
    int64_t positionMs = 0;
    int sessionCount = 0;
    int sessionIndex = 0;

    MediaButton hoveredButton = MediaButton::None;
    bool isScrubbing = false;

    float volumeLevel = 0.0f;
    bool volumeMuted = false;
    float volumeHudAlpha = 0.0f;

    bool hasBattery = false;
    float batteryLevel = 1.0f;
    int batteryPercent = 100;
    bool batteryPluggedIn = false;
    bool batteryCharging = false;
    bool batteryLow = false;
    bool batteryCritical = false;
    float batteryHudAlpha = 0.0f;

    AudioDeviceKind audioDeviceKind = AudioDeviceKind::Speaker;
    std::wstring audioDeviceName;
    bool audioDeviceConnected = false;
    float deviceHudAlpha = 0.0f;

    bool micActive = false;
    std::wstring micAppName;
    bool camActive = false;
    std::wstring camAppName;

    int activeTab = 0;       // 0 = Media, 1 = Weather, 2 = Mixer, 3 = Chikoo, 4 = Focus, 5 = Clips
    float tabSlide = 0.0f;   // Spring-smoothed horizontal slide 0.0f..5.0f

    WeatherSnapshot weather;
    bool useFahrenheit = false;

    std::vector<AppAudioSession> mixerApps;
    int draggingMixerRow = -1;

    ChikooSnapshot chikoo;
    float keycapPress = 0.0f;       // 0.0f (up) .. 1.0f (depressed)
    float chikooBubbleAlpha = 0.0f; // 0.0f (tucked) .. 1.0f (detached beside notch)

    PomodoroSnapshot pomodoro;

    bool clipboardEnabled = true;
    ClipboardSnapshot clipboard;

    bool btAvailable = false;
    bool btEnabled = false;
    bool btToastActive = false;
    std::wstring btToastTitle;
    std::wstring btToastStatus;
    bool btToastPositive = true; // true = On/Connected, false = Off/Disconnected
    std::wstring btBatteryDevice;
    int btBatteryPercent = -1; // 0..100, or -1 if none

    float animTime = 0.0f;

    bool calendarEnabled = true;
    CalendarSnapshot calendar;
};

class Renderer {
public:
    bool initialize(HWND hwnd, UINT physWidth, UINT physHeight, float dpi);
    bool resize(UINT physWidth, UINT physHeight, float dpi);
    void updateAlbumArt(const std::vector<uint8_t>& bytes, uint64_t version);
    void render(const NotchVisualState& state);

    MediaButton hitTestMediaButton(float lx, float ly, const NotchVisualState& state) const;
    bool hitTestSeekBar(float lx, float ly, const NotchVisualState& state, float& outProgress) const;
    int hitTestTabBar(float lx, float ly, const NotchVisualState& state) const;
    bool hitTestMixerRow(float lx, float ly, const NotchVisualState& state,
                         int& outRow, bool& outIsMuteBtn, float& outVolume) const;
    bool hitTestChikooReset(float lx, float ly, const NotchVisualState& state) const;
    bool hitTestChikooBubble(float lx, float ly, const NotchVisualState& state) const;
    bool hitTestSettingsGear(float lx, float ly, const NotchVisualState& state) const;
    CalendarAction hitTestCalendar(float lx, float ly, const NotchVisualState& state, int& outRow) const;
    PomodoroButton hitTestPomodoroButton(float lx, float ly, const NotchVisualState& state) const;
    ClipboardAction hitTestClipboard(float lx, float ly, const NotchVisualState& state, int& outRow) const;
    bool isMarqueeActive() const { return m_marqueeActive; }
    D2D1_COLOR_F getAccentColor() const { return m_accentColor; }

private:
    struct ButtonLayout {
        D2D1_RECT_F prev{};
        D2D1_RECT_F playPause{};
        D2D1_RECT_F next{};
        D2D1_RECT_F badge{};
        D2D1_RECT_F seekTrack{};
        D2D1_RECT_F seekHit{};
    };

    bool createDeviceResources();
    bool createSwapChainResources(HWND hwnd, UINT physWidth, UINT physHeight, float dpi);
    void extractDominantColor(IWICBitmapSource* source);

    ComPtr<ID2D1PathGeometry> buildNotchGeometry(const NotchVisualState& s);
    ButtonLayout computeLayout(const NotchVisualState& s) const;
    std::wstring formatBadgeText(const NotchVisualState& s) const;

    void drawAlbumArt(const D2D1_RECT_F& rect, float radius, float opacity);
    void drawAmbientGlow(float xL, float artTop, float opacity);
    void drawEqualizer(float x, float centerY, float animTime, bool playing, float opacity);
    void drawPlayerLogo(float cx, float cy, float r, const std::wstring& appName, float opacity);
    void drawPlayerBadge(const NotchVisualState& s, const D2D1_RECT_F& pillRect, float opacity);
    void drawProgressBar(const NotchVisualState& s, const D2D1_RECT_F& trackRect, float opacity);
    void drawMarqueeText(const std::wstring& text, IDWriteTextFormat* fmt, const D2D1_RECT_F& rect,
                         ID2D1Brush* brush, float animTime);

    void drawSpeakerIcon(float cx, float cy, float level, bool muted, float opacity);
    void drawVolumeHud(const NotchVisualState& s, float opacity);
    void drawExpandedVolumeInline(const NotchVisualState& s, float opacity);

    void drawCompactMedia(const NotchVisualState& s, float opacity);
    void drawExpandedMedia(const NotchVisualState& s, float opacity);
    void drawPrevIcon(const D2D1_RECT_F& r, float opacity);
    void drawNextIcon(const D2D1_RECT_F& r, float opacity);
    void drawPlayPauseIcon(const D2D1_RECT_F& r, bool isPlaying, float opacity);

    void drawBatteryIcon(float x, float cy, float level, bool charging, bool pluggedIn,
                         bool low, bool critical, float animTime, float opacity);
    void drawBatteryHud(const NotchVisualState& s, float opacity);
    void drawExpandedBatteryBadge(const NotchVisualState& s, float opacity);

    void drawEarbudsIcon(float cx, float cy, float opacity);
    void drawHeadphonesIcon(float cx, float cy, float opacity);
    void drawMicIcon(float cx, float cy, float opacity, ID2D1Brush* brush);
    void drawCamIcon(float cx, float cy, float opacity, ID2D1Brush* brush);
    void drawDeviceHud(const NotchVisualState& s, float opacity);
    void drawIdleStatusIndicators(const NotchVisualState& s, float opacity);
    void drawExpandedStatusPills(const NotchVisualState& s, float opacity);

    void drawTabBar(const NotchVisualState& s, float opacity);
    void drawSettingsGear(const NotchVisualState& s, float opacity);
    void drawWeatherIcon(float cx, float cy, float scale, int wmoCode, bool isDay, float opacity);
    void drawExpandedEmptyMedia(const NotchVisualState& s, float opacity);
    void drawExpandedWeather(const NotchVisualState& s, float opacity);
    void drawExpandedMixer(const NotchVisualState& s, float opacity);
    void drawKeycapGraphic(float cx, float cy, float size, float press,
                           const std::wstring& legend, D2D1_COLOR_F glowColor, float opacity);
    void drawExpandedChikoo(const NotchVisualState& s, float opacity);
    void drawExpandedPomodoro(const NotchVisualState& s, float opacity);
    void drawExpandedClipboard(const NotchVisualState& s, float opacity);
    void drawChikooBubble(const NotchVisualState& s);

    void drawBluetoothIcon(float cx, float cy, bool enabled, float opacity, ID2D1Brush* brush);
    void drawExpandedCalendar(const NotchVisualState& s, float opacity);

    float m_logicalWidth = 0.0f;
    float m_logicalHeight = 0.0f;
    uint64_t m_loadedArtVersion = 0;
    bool m_marqueeActive = false;
    D2D1_COLOR_F m_accentColor = D2D1::ColorF(0.24f, 0.84f, 0.56f, 1.0f);

    ComPtr<ID3D11Device> m_d3dDevice;
    ComPtr<IDXGIDevice> m_dxgiDevice;
    ComPtr<IDXGISwapChain1> m_swapChain;

    ComPtr<ID2D1Factory1> m_d2dFactory;
    ComPtr<ID2D1Device> m_d2dDevice;
    ComPtr<ID2D1DeviceContext> m_d2dContext;
    ComPtr<ID2D1Bitmap1> m_d2dTarget;
    ComPtr<ID2D1StrokeStyle> m_roundStroke;
    ComPtr<ID2D1SolidColorBrush> m_fillBrush;
    ComPtr<ID2D1SolidColorBrush> m_borderBrush;
    ComPtr<ID2D1SolidColorBrush> m_textBrush;
    ComPtr<ID2D1SolidColorBrush> m_subtextBrush;
    ComPtr<ID2D1SolidColorBrush> m_accentBrush;
    ComPtr<ID2D1SolidColorBrush> m_btnBgBrush;
    ComPtr<ID2D1SolidColorBrush> m_logoBrush;

    ComPtr<IDWriteFactory> m_dwriteFactory;
    ComPtr<IDWriteTextFormat> m_titleFormat;
    ComPtr<IDWriteTextFormat> m_artistFormat;
    ComPtr<IDWriteTextFormat> m_compactFormat;
    ComPtr<IDWriteTextFormat> m_badgeFormat;
    ComPtr<IDWriteTextFormat> m_timeFormat;
    ComPtr<IDWriteTextFormat> m_timeRightFormat;
    ComPtr<IDWriteTextFormat> m_microFormat;

    ComPtr<IWICImagingFactory> m_wicFactory;
    ComPtr<ID2D1Bitmap> m_albumArt;

    ComPtr<IDCompositionDevice> m_dcompDevice;
    ComPtr<IDCompositionTarget> m_dcompTarget;
    ComPtr<IDCompositionVisual> m_dcompVisual;
};