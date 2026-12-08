#pragma once
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "google_calendar_auth.hpp"

constexpr UINT WM_CALENDAR_UPDATED = WM_APP + 31;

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
    bool googleSignedIn = false;
    bool googleAuthInProgress = false;
    bool googleSyncing = false;
    std::wstring statusText;
    CalendarEvent nextEvent;
    std::vector<CalendarEvent> upcomingEvents; // Up to 4 upcoming/live events
    std::wstring icsPath;
};

class CalendarService {
public:
    CalendarService();
    ~CalendarService();

    // Optional HWND to receive WM_CALENDAR_UPDATED when background OAuth/sync completes.
    void setNotifyHwnd(HWND hwnd) { m_notifyHwnd = hwnd; }

    // Reloads calendar.ics if modified, schedules Google sync every 5 min, and refreshes countdowns.
    // Returns true if the displayed snapshot changed.
    bool tick(bool forceReload = false);

    // Returns true once when a meeting is <= 5 minutes away or just started.
    bool consumeReminderToast(std::wstring& outTitle, std::wstring& outStatus);

    // Opens %LOCALAPPDATA%\Viz-Notch in Explorer for calendar.ics / google_oauth.json.
    void openCalendarFolder() const;

    // Interactive Google OAuth 2.0 sign-in / sign-out / manual refresh.
    void startGoogleSignIn();
    void signOutGoogle();
    void triggerGoogleSync();
    void shutdown();

    CalendarSnapshot getSnapshot() const;

private:
    std::wstring resolveIcsPath() const;
    void reloadIcsFromDisk();
    void rebuildSnapshotLocked(int64_t nowSec);
    void notifyUi() const;

    static bool parseIcsDateTime(const std::wstring& rawVal, int64_t& outSec, bool& outAllDay);
    static std::wstring extractJoinUrl(const std::wstring& text);
    static std::wstring formatTimeOfDay(int64_t epochSec);
    static std::wstring formatCountdown(int64_t nowSec, const CalendarEvent& ev, bool& outIsLive, int& outMinsUntil);
    static int64_t currentLocalEpochSec();

    HWND m_notifyHwnd = nullptr;
    std::wstring m_icsPath;
    uint64_t m_lastFileWriteTime = 0;
    int64_t m_lastTickMinute = -1;
    bool m_hasFile = false;

    GoogleCalendarClient m_google;
    std::atomic<bool> m_cancelFlag{ false };
    std::atomic<bool> m_authInProgress{ false };
    std::atomic<bool> m_syncInProgress{ false };
    std::atomic<bool> m_dirty{ false };
    uint64_t m_lastGoogleSyncMs = 0;

    std::thread m_authThread;
    std::thread m_syncThread;

    mutable std::mutex m_mutex;
    std::vector<CalendarEvent> m_icsEvents;
    std::vector<CalendarEvent> m_googleEvents;
    std::wstring m_statusText;
    CalendarSnapshot m_snapshot;

    int64_t m_lastRemindedStartSec = 0;
    bool m_hasPendingToast = false;
    std::wstring m_toastTitle;
    std::wstring m_toastStatus;
};