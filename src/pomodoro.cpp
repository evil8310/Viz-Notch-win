#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "pomodoro.hpp"
#include <algorithm>
#include <cstdio>

namespace {
    template <typename T>
    T clampSafe(T val, T lo, T hi) {
        if (hi < lo) return lo;
        return std::clamp(val, lo, hi);
    }

    std::wstring formatClockMs(int64_t ms) {
        if (ms < 0) ms = 0;
        int64_t totalSec = (ms + 999) / 1000;
        int64_t mins = totalSec / 60;
        int64_t secs = totalSec % 60;
        wchar_t buf[24] = {};
        std::swprintf(buf, ARRAYSIZE(buf), L"%02lld:%02lld", mins, secs);
        return buf;
    }

    const wchar_t* labelForPhase(PomodoroPhase p) {
        switch (p) {
        case PomodoroPhase::ShortBreak: return L"Short Break";
        case PomodoroPhase::LongBreak:  return L"Long Break";
        default:                        return L"Focus";
        }
    }
}

PomodoroTimer::PomodoroTimer() {
    m_totalMs = currentBaseDurationMs();
    m_remainingMs = m_totalMs;
    m_lastDisplayedSec = (m_remainingMs + 999) / 1000;
    rebuildLabels();
}

int64_t PomodoroTimer::durationForPhase(PomodoroPhase phase) const {
    int mins = m_focusMin;
    if (phase == PomodoroPhase::ShortBreak)     mins = m_shortBreakMin;
    else if (phase == PomodoroPhase::LongBreak) mins = m_longBreakMin;
    return static_cast<int64_t>(std::max(1, mins)) * 60 * 1000;
}

int64_t PomodoroTimer::currentBaseDurationMs() const {
    if (m_customMode) {
        return static_cast<int64_t>(clampSafe(m_customMin, 1, 180)) * 60 * 1000;
    }
    return durationForPhase(m_phase);
}

void PomodoroTimer::rebuildLabels() {
    m_timeLabel = formatClockMs(m_remainingMs);
    m_phaseLabel = m_customMode ? L"Custom Timer" : labelForPhase(m_phase);
}

void PomodoroTimer::configure(int focusMin, int shortBreakMin, int longBreakMin,
                              bool autoStartNext, bool playChime) {
    m_focusMin      = clampSafe(focusMin, 1, 120);
    m_shortBreakMin = clampSafe(shortBreakMin, 1, 60);
    m_longBreakMin  = clampSafe(longBreakMin, 1, 60);
    m_autoStartNext = autoStartNext;
    m_playChime     = playChime;

    if (!m_customMode && !m_running && m_remainingMs == m_totalMs) {
        m_totalMs = currentBaseDurationMs();
        m_remainingMs = m_totalMs;
        m_lastDisplayedSec = (m_remainingMs + 999) / 1000;
        rebuildLabels();
    }
}

void PomodoroTimer::toggleCustomMode() {
    m_customMode = !m_customMode;
    m_running = false;
    m_totalMs = currentBaseDurationMs();
    m_remainingMs = m_totalMs;
    m_lastDisplayedSec = (m_remainingMs + 999) / 1000;
    rebuildLabels();
}

void PomodoroTimer::adjustCustomMinutes(int deltaMin) {
    if (!m_customMode) return;

    m_customMin = clampSafe(m_customMin + deltaMin, 1, 180);

    if (!m_running && m_remainingMs == m_totalMs) {
        m_totalMs = currentBaseDurationMs();
        m_remainingMs = m_totalMs;
    } else {
        int64_t deltaMs = static_cast<int64_t>(deltaMin) * 60 * 1000;
        int64_t maxMs = 180LL * 60 * 1000;
        m_remainingMs = clampSafe<int64_t>(m_remainingMs + deltaMs, 1000, maxMs);
        if (m_remainingMs > m_totalMs) {
            m_totalMs = m_remainingMs;
        }
    }

    m_lastDisplayedSec = (m_remainingMs + 999) / 1000;
    rebuildLabels();
}

void PomodoroTimer::toggleStartPause() {
    if (m_running) {
        tick();
        m_running = false;
    } else {
        if (m_remainingMs <= 0) {
            m_totalMs = currentBaseDurationMs();
            m_remainingMs = m_totalMs;
        }
        m_running = true;
        m_lastTickMs = GetTickCount64();
    }
    rebuildLabels();
}

void PomodoroTimer::reset() {
    m_running = false;
    m_totalMs = currentBaseDurationMs();
    m_remainingMs = m_totalMs;
    m_lastDisplayedSec = (m_remainingMs + 999) / 1000;
    rebuildLabels();
}

void PomodoroTimer::skipPhase() {
    if (m_customMode) return;
    m_running = false;
    advancePhase(false);
}

void PomodoroTimer::cyclePreset() {
    if (m_customMode) {
        // 5m -> 10m -> 15m -> 30m -> 60m -> 5m
        if (m_customMin < 5)       m_customMin = 5;
        else if (m_customMin < 10) m_customMin = 10;
        else if (m_customMin < 15) m_customMin = 15;
        else if (m_customMin < 30) m_customMin = 30;
        else if (m_customMin < 60) m_customMin = 60;
        else                       m_customMin = 5;

        m_running = false;
        m_totalMs = currentBaseDurationMs();
        m_remainingMs = m_totalMs;
        m_lastDisplayedSec = (m_remainingMs + 999) / 1000;
        rebuildLabels();
        return;
    }

    // Pomodoro: 25/5 -> 50/10 -> 15/3 -> 45/15 -> 25/5
    if (m_focusMin == 25) {
        m_focusMin = 50; m_shortBreakMin = 10; m_longBreakMin = 20;
    } else if (m_focusMin == 50) {
        m_focusMin = 15; m_shortBreakMin = 3;  m_longBreakMin = 10;
    } else if (m_focusMin == 15) {
        m_focusMin = 45; m_shortBreakMin = 15; m_longBreakMin = 25;
    } else {
        m_focusMin = 25; m_shortBreakMin = 5;  m_longBreakMin = 15;
    }

    m_running = false;
    m_phase = PomodoroPhase::Focus;
    m_totalMs = currentBaseDurationMs();
    m_remainingMs = m_totalMs;
    m_lastDisplayedSec = (m_remainingMs + 999) / 1000;
    rebuildLabels();
}

void PomodoroTimer::advancePhase(bool completedNormally) {
    if (m_customMode) {
        if (completedNormally) {
            m_toastTitle = L"Timer Complete";
            m_toastStatus = L"Time's Up";
            m_hasPendingToast = true;
            if (m_playChime) {
                MessageBeep(MB_ICONASTERISK);
            }
        }
        m_running = false;
        m_totalMs = currentBaseDurationMs();
        m_remainingMs = m_totalMs;
        m_lastDisplayedSec = (m_remainingMs + 999) / 1000;
        rebuildLabels();
        return;
    }

    if (completedNormally) {
        if (m_phase == PomodoroPhase::Focus) {
            ++m_completedFocusCount;
            bool isLong = (m_completedFocusCount % std::max(1, m_sessionsBeforeLongBreak)) == 0;
            m_phase = isLong ? PomodoroPhase::LongBreak : PomodoroPhase::ShortBreak;
            m_toastTitle = L"Focus Complete";
            m_toastStatus = isLong ? L"Long Break" : L"Short Break";
        } else {
            m_phase = PomodoroPhase::Focus;
            m_toastTitle = L"Break Over";
            m_toastStatus = L"Back to Focus";
        }
        m_hasPendingToast = true;
        if (m_playChime) {
            MessageBeep(MB_ICONASTERISK);
        }
    } else {
        m_phase = (m_phase == PomodoroPhase::Focus)
            ? PomodoroPhase::ShortBreak
            : PomodoroPhase::Focus;
    }

    m_totalMs = currentBaseDurationMs();
    m_remainingMs = m_totalMs;
    m_lastDisplayedSec = (m_remainingMs + 999) / 1000;
    m_running = completedNormally && m_autoStartNext;
    if (m_running) {
        m_lastTickMs = GetTickCount64();
    }
    rebuildLabels();
}

bool PomodoroTimer::tick() {
    if (!m_running) return false;

    uint64_t now = GetTickCount64();
    if (m_lastTickMs == 0 || now <= m_lastTickMs) {
        m_lastTickMs = now;
        return false;
    }

    int64_t elapsed = static_cast<int64_t>(now - m_lastTickMs);
    m_lastTickMs = now;

    m_remainingMs -= elapsed;
    if (m_remainingMs <= 0) {
        m_remainingMs = 0;
        advancePhase(true);
        return true;
    }

    int64_t dispSec = (m_remainingMs + 999) / 1000;
    if (dispSec != m_lastDisplayedSec) {
        m_lastDisplayedSec = dispSec;
        rebuildLabels();
        return true;
    }
    return false;
}

bool PomodoroTimer::consumeCompletionToast(std::wstring& outTitle, std::wstring& outStatus) {
    if (!m_hasPendingToast) return false;
    m_hasPendingToast = false;
    outTitle = m_toastTitle;
    outStatus = m_toastStatus;
    return true;
}

PomodoroSnapshot PomodoroTimer::getSnapshot() const {
    PomodoroSnapshot s;
    s.phase = m_phase;
    s.isCustomMode = m_customMode;
    s.isRunning = m_running;
    s.isActive = m_running || (m_remainingMs < m_totalMs);
    s.remainingMs = std::max<int64_t>(0, m_remainingMs);
    s.totalMs = std::max<int64_t>(1, m_totalMs);
    s.progress = clampSafe(
        1.0f - static_cast<float>(s.remainingMs) / static_cast<float>(s.totalMs),
        0.0f, 1.0f);
    s.completedFocusCount = m_completedFocusCount;
    s.focusMinutes = m_focusMin;
    s.shortBreakMinutes = m_shortBreakMin;
    s.longBreakMinutes = m_longBreakMin;
    s.customMinutes = m_customMin;
    s.timeLabel = m_timeLabel;
    s.phaseLabel = m_phaseLabel;
    return s;
}