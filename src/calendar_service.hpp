#pragma once
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

struct CalendarEvent {
    std::wstring summary;
    std::wstring location;
    std::wstring joinUrl;      // Extracted Meet / Zoom / Teams URL if present
    int64_t startEpochSec = 0; // Local-equivalent seconds since 1601 (FILETIME / 10^7)
    int64_t endEpochSec = 0;
    bool allDay = false;

    std::wstring timeRangeLabel; // e.g. "2:30 PM - 3:00 PM"
    std::wstring countdownLabel; // e.g. "in 12m", "Now • 18m left"
    int minutesUntilStart = 0;
    bool isLive = false;
};

struct CalendarSnapshot {
    bool hasFile = false;
    bool hasUpcoming = false;
    CalendarEvent nextEvent;
    std::vector<CalendarEvent> upcomingEvents; // Up to 4 upcoming/live events
    std::wstring icsPath;
};

class CalendarService {
public:
    CalendarService();

    // Reloads calendar.ics if modified and refreshes countdown labels.
    // Returns true if the displayed snapshot changed.
    bool tick(bool forceReload = false);

    // Returns true once when a meeting is <= 5 minutes away or just started.
    bool consumeReminderToast(std::wstring& outTitle, std::wstring& outStatus);

    // Opens %LOCALAPPDATA%\Viz-Notch in Explorer so the user can drop/edit calendar.ics.
    void openCalendarFolder() const;

    CalendarSnapshot getSnapshot() const;

private:
    std::wstring resolveIcsPath() const;
    void reloadFromDisk();
    static bool parseIcsDateTime(const std::wstring& rawVal, int64_t& outSec, bool& outAllDay);
    static std::wstring extractJoinUrl(const std::wstring& text);
    static std::wstring formatTimeOfDay(int64_t epochSec);
    static std::wstring formatCountdown(int64_t nowSec, const CalendarEvent& ev, bool& outIsLive, int& outMinsUntil);
    static int64_t currentLocalEpochSec();

    std::wstring m_icsPath;
    uint64_t m_lastFileWriteTime = 0;
    int64_t m_lastTickMinute = -1;
    bool m_hasFile = false;

    std::vector<CalendarEvent> m_allEvents;
    CalendarSnapshot m_snapshot;

    int64_t m_lastRemindedStartSec = 0;
    bool m_hasPendingToast = false;
    std::wstring m_toastTitle;
    std::wstring m_toastStatus;
};