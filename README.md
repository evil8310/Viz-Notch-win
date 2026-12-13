# Viz-Notch

A native Windows desktop enhancement suite built with C++, Direct3D 11, Direct2D, and DirectComposition. Viz-Notch brings a spring-animated dynamic notch, audio-reactive perimeter lighting, live synced desktop lyrics, custom HLSL cosmic shaders, system telemetry, and an ambient lockscreen to Windows 10 and 11.

![Platform](https://img.shields.io/badge/platform-Windows%2010%20%2F%2011-0078D6?style=flat-square)
![Language](https://img.shields.io/badge/C%2B%2B-Win32%20%7C%20D3D11%20%7C%20D2D1-blue?style=flat-square)
[![License](https://img.shields.io/github/license/evil8310/Viz-Notch-win?style=flat-square)](LICENSE)
[![Release](https://img.shields.io/badge/release-v1.0.6-24d68f?style=flat-square)](https://github.com/evil8310/Viz-Notch-win/releases/latest)

<!-- Replace with your own screenshots or GIFs -->
<!-- ![Viz-Notch Preview](docs/preview.png) -->

---

## Features

### Dynamic Notch Overlay
A spring-animated top-edge pill that smoothly transitions between **Hidden**, **Slim Slit** (over maximized windows), **Idle**, **Peek**, and **Expanded** states, with automatic fullscreen hiding and per-monitor DPI scaling.

Swipe horizontally (or `Shift + Scroll`) across **7 built-in modules**:
- **Media** — Live playback controls, scrubbing seek bar, multi-session switcher, album art with dominant-color ambient glow, animated equalizer, and player badges (Spotify, YouTube Music, Chrome, Firefox, Edge, Apple Music, VLC).
- **Weather** — Current conditions, 6-hour forecast, auto-location or pinned city, °C/°F toggle, and idle notch temperature pill.
- **Mixer** — Per-app Windows audio volume sliders and one-click mute toggles.
- **Chikoo** — Real-time typing speed tracker (WPM, KPS, peak WPM, keystroke history graph) using Windows Raw Input, plus an optional pop-out circular WPM satellite bubble.
- **Focus** — Pomodoro and custom countdown timers with presets, cycle indicators, and completion toasts.
- **Clips** — Clipboard history manager with pin, copy, delete, and clear-unpinned controls.
- **Calendar** — Upcoming meeting countdowns and one-click Join buttons via Google Calendar sync or local `.ics` files.

### System HUDs & Privacy Indicators
- Animated **Volume HUD** (plus scroll-wheel volume control directly over the notch).
- **Battery HUD** and expanded battery badge for charging, low, and critical states.
- **USB & Bluetooth Toasts** with device connection status and Bluetooth battery levels.
- Live **Microphone** (orange) and **Camera** (green) privacy indicators.

### Beat Glow (Audio-Reactive Perimeter Lighting)
- 5 lighting styles: **Ambient Pulse**, **Neon Runner**, **Liquid Flow**, **Dual Comet**, and **Prism Wave**.
- Seamless outline tracing around the notch shape.
- Configurable reactivity, thickness, opacity, color themes (Album Art, Cyber Neon, Sunset, Emerald, Rainbow), and independent monitor selection.

### Desktop Layer
Renders directly behind desktop windows with optional click-through media controls:
- **Live Lyrics Mode** — Full-screen synced lyrics powered by a 4-provider parallel lookup waterfall (**LRCLIB**, **SimpMusic**, **KuGou**, **NetEase**) with local disk caching, **Enhanced LRC** (`<mm:ss.xx>`) word-level timing support, strict duration matching, 5 visual styles (**Node**, **Drift**, **Editorial / AMV**, **Matrix**, **Constellation** with stanza-based resets), 8 color themes, timing offset adjustment, scale, opacity, and dark backdrop toggle.
- **Automatic Desktop Fallback** — Seamlessly displays your configured Desktop Layer while lyrics are fetching or when no synced lyrics are available for a track.
- **Music & Cosmic Shaders** — **Turntable** (spinning vinyl & tonearm), **Album Sleeve** (peeking vinyl), **Ambient Aura**, plus custom D3D11 HLSL shaders (**Event Horizon**, **Solar Eclipse**, **Celestial Orrery**) with audio reactivity and floating star particles.
- **Desktop Clock & Telemetry HUD** — 7 customizable clock faces and live **CPU / RAM / GPU** ring gauges pinned to any corner.

### Ambient Lockscreen (`Ctrl + Alt + L`)
- Launches via hotkey, Settings preview, or configurable inactivity timer.
- 4 backdrops (**OLED Black**, **Ambient Aura**, **Album Wash**, **Live Lyrics**) and 3 layout presets (**Classic Center**, **Editorial Split**, **Minimal Corner**).
- Optional interactive media controls, telemetry strip, weather/battery status, and OLED burn-in drift protection.

### System & Quality of Life
- **See-Through Taskbar** — Clear, Blur, or Album Tint taskbar styling.
- **Battery-Saver Throttling** — Automatically caps ambient animations to 30 FPS and pauses particles on battery or low power.
- **1-Click Self-Updater** — Checks GitHub Releases and silently downloads, installs, and relaunches updates from Settings.
- **Multi-Monitor Support** — Assign the notch, Beat Glow, Desktop Layer, and Lockscreen to independent displays.

---

## Installation

1. Download the latest **`Viz-Notch-Setup-1.0.6.exe`** from the [Releases](https://github.com/evil8310/Viz-Notch-win/releases/latest) page.
2. Run the installer. It installs Viz-Notch and optionally launches it at Windows startup.
   > **Note:** Until code signing is active, Windows Defender SmartScreen may show an *"Unknown publisher"* prompt—click **More info → Run anyway** to proceed.
3. Access **Settings** anytime by clicking the gear icon in the expanded notch or right-clicking the **Viz-Notch** system tray icon.

---

## Controls & Shortcuts

| Action | Control |
| :--- | :--- |
| Expand / collapse notch | Hover to Peek, click to Expand |
| Switch expanded tabs | Click tab, drag horizontally, horizontal scroll, or `Shift + Scroll` |
| Adjust system volume | Mouse wheel over the notch |
| Toggle Ambient Lockscreen | `Ctrl + Alt + L` |
| Dismiss Lockscreen | `Esc`, `Space`, `Enter`, right-click, or click **Unlock** |
| Open context menu | Right-click the notch or system tray icon |
| Hide / show notch | Double-click the system tray icon |

---

## Changelog

### v1.0.6
- **In-App Updater Fix:** Corrected the GitHub Releases repository endpoint (`evil8310/Viz-Notch-win`) so update checks and silent upgrades resolve releases properly.
- **Repository Hygiene:** Untracked and ignored `build/` and `dist/` artifacts.

### v1.0.5
- **4-Provider Synced Lyrics Waterfall:** Added **SimpMusic** and **KuGou** alongside **LRCLIB** and **NetEase** in a 2-stage parallel lookup with local LRC caching.
- **Enhanced LRC & Sync Accuracy:** Added word-level `<mm:ss.xx>` Enhanced LRC parsing, tightened duration matching to a 5.5s threshold, and added safer `[offset:]` clamping (`±15s`).
- **Stanza-Driven Constellation Mode:** Each new stanza or verse now initiates a fresh constellation from a clean coordinate away from fading lyrics, with uniform anchor clamping and locked hero star-to-label alignment.
- **Seamless Desktop Layer Fallback:** Automatically renders the Desktop Layer while lyrics are loading or when no synced lyrics exist for the active track.

### v1.0.0 – v1.0.4
- Initial public releases introducing the spring-animated Dynamic Notch (7 modules), System HUDs & privacy indicators, Beat Glow perimeter lighting, Desktop Layer (Live Lyrics, Turntable, Album Sleeve, HLSL cosmic shaders, Clock & Telemetry), Ambient Lockscreen, See-Through Taskbar, Battery-Saver throttling, multi-monitor assignment, and the 1-click self-updater.

---

## Building from Source

### Prerequisites
- **Windows 10 / 11** (x64)
- **Visual Studio 2022** with the *Desktop development with C++* workload
- **CMake 3.20+**
- **Inno Setup 6** *(optional, for compiling the Windows installer)*

### 1. Configure & Build (Release)
```powershell
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

The compiled executable will be generated at `build\Release\Viz-Notch.exe`.

### 2. Package Windows Installer *(Optional)*
```powershell
& "C:\Program Files (x86)\Inno Setup 6\ISCC.exe" "installer\Viz-Notch.iss"
```

The installer will be output to `dist\Viz-Notch-Setup-1.0.6.exe`.
