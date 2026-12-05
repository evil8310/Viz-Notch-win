#pragma once
#include <windows.h>
#include <array>
#include <cstdint>
#include <deque>
#include <string>

struct ChikooSnapshot {
    float wpm = 0.0f;
    float kps = 0.0f;
    float peakWpm = 0.0f;
    uint64_t totalKeys = 0;
    bool isTyping = false;
    std::wstring lastKey;
    std::array<float, 20> wpmHistory{};
};

class ChikooMonitor {
public:
    ChikooMonitor() = default;
    ~ChikooMonitor();

    ChikooMonitor(const ChikooMonitor&) = delete;
    ChikooMonitor& operator=(const ChikooMonitor&) = delete;

    bool initialize(HWND hwnd);
    void shutdown();

    // Returns true on a new physical key-down stroke (ignoring OS key repeat)
    bool handleRawInput(LPARAM lParam);

    // Decays rolling WPM window & samples sparkline history; returns true if visuals changed
    bool tick();

    void resetStats();

    const ChikooSnapshot& getSnapshot() const { return m_snapshot; }

private:
    void recomputeMetrics(uint64_t nowMs);
    void clearStaleHeldKeys(uint64_t nowMs);

    HWND m_hwnd = nullptr;
    bool m_registered = false;

    ChikooSnapshot m_snapshot;
    std::deque<uint64_t> m_wpmStrokeTimes;     // Typing-character timestamps for WPM/KPS
    std::array<bool, 256> m_keyHeld{};
    std::array<uint64_t, 256> m_keyHeldSinceMs{};

    uint64_t m_lastStrokeMs = 0;
    uint64_t m_lastHistorySampleMs = 0;
};