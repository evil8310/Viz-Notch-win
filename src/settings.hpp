#pragma once
#include <windows.h>
#include <string>

constexpr UINT WM_SETTINGS_CHANGED     = WM_APP + 6;
constexpr UINT WM_CHIKOO_RESET_REQ     = WM_APP + 7;
constexpr UINT WM_AMBIENT_LOCK_TRIGGER = WM_APP + 20;
constexpr UINT WM_LOCK_MEDIA_CMD       = WM_APP + 22;

struct AppSettings {
    // General & Two Screens
    bool startWithWindows = false;
    bool autoHideFullscreen = true;
    bool slimOnMaximized = true;
    int monitorIndex = 0;            // 0 = Primary / first display
    int defaultIdleTab = 1;          // 0 = Media, 1 = Weather, 2 = Mixer, 3 = Chikoo, 4 = Focus, 5 = Clips, 6 = Cal
    bool scrollVolume = true;
    bool swipeTabs = true;
    int batterySaverMode = 1;        // 0 = Off, 1 = Auto (Energy Saver / <=20%), 2 = Always on Battery

    // Modules & Visual Effects
    bool enableWeather = true;
    bool showIdleWeather = true;
    std::wstring weatherCity; // Empty = Auto (Windows Location / IP)
    bool useFahrenheit = false;
    bool enableMixer = true;
    bool enableChikoo = true;
    bool showChikooBubble = true;
    bool enableClipboardHistory = true;
    bool enableCalendar = true;
    int taskbarMode = 0;             // 0 = Off, 1 = Clear, 2 = Blur, 3 = Album Tint

    // Beat Glow
    int beatGlowMode = 0;            // 0 = Off, 1 = Ambient Pulse, 2 = Neon Runner, 3 = Liquid Flow, 4 = Dual Comet, 5 = Prism Wave
    int beatGlowReactivity = 1;      // 0 = Subtle, 1 = Medium, 2 = Vivid, 3 = Overdrive
    float beatGlowThickness = 10.0f; // 2.0 .. 28.0 px
    float beatGlowOpacity = 0.85f;   // 0.15 .. 1.0
    bool beatGlowOutlineNotch = true;
    int beatGlowColorTheme = 0;      // 0 = Album Art, 1 = Cyber Neon, 2 = Sunset, 3 = Emerald, 4 = Rainbow
    int beatGlowMonitorIndex = -1;   // -1 = Follow Notch, 0..N-1 = Monitor index

    // Phase 3.1: Desktop Layer
    int desktopMode = 0;             // 0=Off, 1=Turntable, 2=Album Sleeve, 3=Ambient Aura, 4=Event Horizon, 5=Solar Eclipse, 6=Celestial Orrery
    int desktopColorTheme = 0;       // 0..5 base themes + 6..11 space themes
    int desktopCardStyle = 0;        // 0 = Frosted Dark, 1 = Tinted Glass, 2 = Floating Minimal
    int desktopPosition = 0;         // 0 = Center, 1 = Bottom-Left, 2 = Bottom-Right, 3 = Top-Left, 4 = Top-Right
    float desktopScale = 1.0f;       // 0.60 .. 1.40
    float desktopOpacity = 0.92f;    // 0.20 .. 1.00
    bool desktopAmbientBackdrop = true;
    bool desktopAudioReactive = true;
    bool desktopParticles = true;
    bool desktopVinylDetails = true;
    bool desktopShowTrackInfo = true;
    bool desktopHideWhenIdle = true; // Auto-hide Desktop Layer when no media player/app is open
    int desktopMonitorIndex = -1;      // -1 = Follow Notch, 0..N-1 = Monitor index 

    // Phase 3.2 & 3.4.7: Clock Faces & Lockscreen Desktop Layer
    bool clockDesktopEnabled = false;
    int clockFace = 0;               // 0..6 (7 Clock Faces)
    bool clock24Hour = false;
    bool clockShowSeconds = false;
    bool clockShowDate = true;
    int clockDesktopPosition = 0;    // 0=Top-Center, 1=Center, 2=Bottom-Left, 3=Bottom-Right, 4=Top-Right
    float clockScale = 1.0f;         // 0.60 .. 1.40
    int ambientLockIdleMinutes = 0;  // 0=Off, 1, 3, 5, 10, 15
    int ambientLockBackdrop = 1;     // 0=OLED Black, 1=Ambient Aura, 2=Album Wash, 3=Live Lyrics
    int ambientLockLayout = 0;       // 0=Classic Center, 1=Editorial Split, 2=Minimal Corner
    bool ambientLockShowMedia = true;
    bool ambientLockShowTelemetry = true;
    bool ambientLockInteractive = true;
    bool ambientLockBurnInShift = true;
    int ambientLockMonitorIndex = -1;  // -1 = Follow Notch, 0..N-1 = Monitor index

    // Phase 3.3: Live Lyrics Mode (toggles between Desktop Mode and Live Lyrics Mode)
    bool desktopLiveLyricsMode = false;
    int liveLyricsStyle = 0;         // 0=Node, 1=Drift, 2=Editorial, 3=Matrix, 4=Constellation
    int liveLyricsColorTheme = 0;    // 0=Signature, 1=Album Art, 2=Gold, 3=Ice, 4=Rose, 5=Emerald, 6=Ember, 7=Amethyst
    float liveLyricsScale = 1.0f;    // 0.70 .. 1.40
    float liveLyricsOpacity = 0.95f; // 0.20 .. 1.00
    int liveLyricsOffsetMs = 0;      // -2000 .. +2000 ms
    bool liveLyricsBackdrop = true;

    // Phase 3.4: System Telemetry Desktop Widget
    bool telemetryDesktopEnabled = false;
    int telemetryDesktopPosition = 2; // 0=Top-Left, 1=Top-Right, 2=Bottom-Left, 3=Bottom-Right, 4=Top-Center
    float telemetryScale = 1.0f;      // 0.60 .. 1.40

    // System HUDs & Privacy
    bool enableVolumeHud = true;
    bool enableBatteryHud = true;
    bool enableDeviceHud = true;
    bool enableMicIndicator = true;
    bool enableCamIndicator = true;
};

namespace SettingsStore {
    AppSettings load();
    void save(const AppSettings& s);
    void applyStartWithWindows(bool enable);
}