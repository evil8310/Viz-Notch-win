#pragma once
#include <windows.h>
#include <cstdint>
#include <string>

enum class PomodoroPhase : int {
    Focus = 0,
    ShortBreak = 1,
    LongBreak = 2
};

struct PomodoroSnapshot {
    PomodoroPhase phase = PomodoroPhase::Focus;
    bool isCustomMode = false;
    bool isRunning = false;
    bool isActive = false;       // true when running or paused mid-countdown
    int64_t remainingMs = 25 * 60 * 1000;
    int64_t totalMs = 25 * 60 * 1000;
    float progress = 0.0f;       // 0.0 (start) .. 1.0 (complete)

    int completedFocusCount = 0; // Completed focus sessions today/this run
    int focusMinutes = 25;
    int shortBreakMinutes = 5;
    int longBreakMinutes = 15;
    int customMinutes = 10;

    std::wstring timeLabel = L"25:00";
    std::wstring phaseLabel = L"Focus";
};

class PomodoroTimer {
public:
    PomodoroTimer();

    void configure(int focusMin, int shortBreakMin, int longBreakMin,
                   bool autoStartNext, bool playChime);

    void toggleCustomMode();
    void adjustCustomMinutes(int deltaMin);

    void toggleStartPause();
    void reset();
    void skipPhase();
    void cyclePreset(); // Pomodoro: 25/5 -> 50/10 -> 15/3 -> 45/15 | Custom: 5 -> 10 -> 15 -> 30 -> 60m

    // Call periodically (~5–60 Hz). Returns true when displayed time or state changed.
    bool tick();

    // Returns true once after a phase/timer finishes, populating a toast title & status.
    bool consumeCompletionToast(std::wstring& outTitle, std::wstring& outStatus);

    PomodoroSnapshot getSnapshot() const;

private:
    int64_t currentBaseDurationMs() const;
    int64_t durationForPhase(PomodoroPhase phase) const;
    void advancePhase(bool completedNormally);
    void rebuildLabels();

    PomodoroPhase m_phase = PomodoroPhase::Focus;
    bool m_customMode = false;
    bool m_running = false;
    int64_t m_totalMs = 25 * 60 * 1000;
    int64_t m_remainingMs = 25 * 60 * 1000;
    uint64_t m_lastTickMs = 0;
    int64_t m_lastDisplayedSec = 25 * 60;

    int m_focusMin = 25;
    int m_shortBreakMin = 5;
    int m_longBreakMin = 15;
    int m_customMin = 10;
    int m_sessionsBeforeLongBreak = 4;
    int m_completedFocusCount = 0;

    bool m_autoStartNext = false;
    bool m_playChime = true;

    bool m_hasPendingToast = false;
    std::wstring m_toastTitle;
    std::wstring m_toastStatus;

    std::wstring m_timeLabel = L"25:00";
    std::wstring m_phaseLabel = L"Focus";
};