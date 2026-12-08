#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "calendar_service.hpp"
#include <shlobj.h>
#include <shellapi.h>
#include <algorithm>
#include <cstdio>
#include <cwctype>
#include <fstream>
#include <sstream>

namespace {
    constexpr int64_t kTicksPerSecond = 10000000LL;
    constexpr uint64_t kGoogleSyncIntervalMs = 5ULL * 60ULL * 1000ULL; // 5 minutes

    int64_t fileTimeToSec(const FILETIME& ft) {
        ULARGE_INTEGER uli{};
        uli.LowPart = ft.dwLowDateTime;
        uli.HighPart = ft.dwHighDateTime;
        return static_cast<int64_t>(uli.QuadPart / kTicksPerSecond);
    }

    FILETIME secToFileTime(int64_t sec) {
        ULARGE_INTEGER uli{};
        uli.QuadPart = static_cast<uint64_t>(std::max<int64_t>(0, sec)) * kTicksPerSecond;
        FILETIME ft{};
        ft.dwLowDateTime = uli.LowPart;
        ft.dwHighDateTime = uli.HighPart;
        return ft;
    }

    std::wstring utf8ToWide(const std::string& s) {
        if (s.empty()) return L"";
        int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
        if (len <= 0) return L"";
        std::wstring out(static_cast<size_t>(len), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), len);
        return out;
    }

    std::wstring unescapeIcsText(const std::wstring& s) {
        std::wstring out;
        out.reserve(s.size());
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == L'\\' && i + 1 < s.size()) {
                wchar_t nxt = s[i + 1];
                if (nxt == L'n' || nxt == L'N') { out.push_back(L' '); ++i; continue; }
                if (nxt == L',' || nxt == L';' || nxt == L'\\') { out.push_back(nxt); ++i; continue; }
            }
            out.push_back(s[i]);
        }
        return out;
    }

    std::wstring trimSpaces(const std::wstring& s) {
        size_t a = 0;
        while (a < s.size() && std::iswspace(s[a])) ++a;
        size_t b = s.size();
        while (b > a && std::iswspace(s[b - 1])) --b;
        return s.substr(a, b - a);
    }
}

CalendarService::CalendarService() {
    m_icsPath = resolveIcsPath();
    std::lock_guard<std::mutex> lock(m_mutex);
    m_snapshot.icsPath = m_icsPath;
    m_snapshot.googleSignedIn = m_google.isSignedIn();
}

CalendarService::~CalendarService() {
    shutdown();
}

void CalendarService::shutdown() {
    m_cancelFlag.store(true);
    if (m_authThread.joinable()) m_authThread.join();
    if (m_syncThread.joinable()) m_syncThread.join();
}

void CalendarService::notifyUi() const {
    if (m_notifyHwnd && IsWindow(m_notifyHwnd)) {
        PostMessageW(m_notifyHwnd, WM_CALENDAR_UPDATED, 0, 0);
    }
}

std::wstring CalendarService::resolveIcsPath() const {
    wchar_t appData[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, appData))) {
        std::wstring dir = std::wstring(appData) + L"\\Viz-Notch";
        CreateDirectoryW(dir.c_str(), nullptr);
        return dir + L"\\calendar.ics";
    }
    return L"calendar.ics";
}

int64_t CalendarService::currentLocalEpochSec() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    FILETIME ft{};
    SystemTimeToFileTime(&st, &ft);
    return fileTimeToSec(ft);
}

bool CalendarService::parseIcsDateTime(const std::wstring& rawVal, int64_t& outSec, bool& outAllDay) {
    outAllDay = false;
    std::wstring v = trimSpaces(rawVal);
    if (v.size() < 8) return false;

    auto parseDigits = [&](size_t pos, size_t count, WORD& dst) -> bool {
        if (pos + count > v.size()) return false;
        int acc = 0;
        for (size_t i = 0; i < count; ++i) {
            wchar_t c = v[pos + i];
            if (c < L'0' || c > L'9') return false;
            acc = acc * 10 + (c - L'0');
        }
        dst = static_cast<WORD>(acc);
        return true;
    };

    SYSTEMTIME st{};
    if (!parseDigits(0, 4, st.wYear) ||
        !parseDigits(4, 2, st.wMonth) ||
        !parseDigits(6, 2, st.wDay)) {
        return false;
    }

    bool isUtc = false;
    if (v.size() >= 15 && (v[8] == L'T' || v[8] == L't')) {
        if (!parseDigits(9, 2, st.wHour) ||
            !parseDigits(11, 2, st.wMinute) ||
            !parseDigits(13, 2, st.wSecond)) {
            return false;
        }
        isUtc = (!v.empty() && (v.back() == L'Z' || v.back() == L'z'));
    } else {
        outAllDay = true;
    }

    if (isUtc) {
        SYSTEMTIME localSt{};
        if (SystemTimeToTzSpecificLocalTime(nullptr, &st, &localSt)) {
            st = localSt;
        }
    }

    FILETIME ft{};
    if (!SystemTimeToFileTime(&st, &ft)) return false;
    outSec = fileTimeToSec(ft);
    return true;
}

std::wstring CalendarService::extractJoinUrl(const std::wstring& text) {
    const wchar_t* prefixes[] = {
        L"https://meet.google.com/",
        L"https://zoom.us/",
        L"https://teams.microsoft.com/",
        L"https://webex.com/",
        L"https://"
    };

    for (const wchar_t* prefix : prefixes) {
        size_t pos = text.find(prefix);
        if (pos == std::wstring::npos) continue;
        size_t end = pos;
        while (end < text.size() && !std::iswspace(text[end]) &&
               text[end] != L'<' && text[end] != L'>' && text[end] != L'"') {
            ++end;
        }
        if (end > pos + 10) {
            return text.substr(pos, end - pos);
        }
    }
    return L"";
}

std::wstring CalendarService::formatTimeOfDay(int64_t epochSec) {
    FILETIME ft = secToFileTime(epochSec);
    SYSTEMTIME st{};
    FileTimeToSystemTime(&ft, &st);
    int h = st.wHour % 12;
    if (h == 0) h = 12;
    wchar_t buf[24] = {};
    std::swprintf(buf, ARRAYSIZE(buf), L"%d:%02d %s", h, st.wMinute, (st.wHour < 12) ? L"AM" : L"PM");
    return buf;
}

std::wstring CalendarService::formatCountdown(int64_t nowSec, const CalendarEvent& ev,
                                              bool& outIsLive, int& outMinsUntil) {
    outIsLive = (nowSec >= ev.startEpochSec && nowSec < ev.endEpochSec);
    if (outIsLive) {
        int64_t remMin = std::max<int64_t>(1, (ev.endEpochSec - nowSec + 59) / 60);
        outMinsUntil = 0;
        wchar_t buf[32] = {};
        if (remMin >= 60) {
            std::swprintf(buf, ARRAYSIZE(buf), L"Now \x2022 %lldh %lldm",
                          static_cast<long long>(remMin / 60), static_cast<long long>(remMin % 60));
        } else {
            std::swprintf(buf, ARRAYSIZE(buf), L"Now \x2022 %lldm left",
                          static_cast<long long>(remMin));
        }
        return buf;
    }

    int64_t diffSec = std::max<int64_t>(0, ev.startEpochSec - nowSec);
    int64_t mins = (diffSec + 59) / 60;
    outMinsUntil = static_cast<int>(mins);

    wchar_t buf[32] = {};
    if (mins < 60) {
        std::swprintf(buf, ARRAYSIZE(buf), L"in %lldm", static_cast<long long>(mins));
    } else if (mins < 24 * 60) {
        int64_t hrs = mins / 60;
        int64_t rem = mins % 60;
        if (rem > 0) {
            std::swprintf(buf, ARRAYSIZE(buf), L"in %lldh %lldm",
                          static_cast<long long>(hrs), static_cast<long long>(rem));
        } else {
            std::swprintf(buf, ARRAYSIZE(buf), L"in %lldh", static_cast<long long>(hrs));
        }
    } else {
        int64_t days = mins / (24 * 60);
        std::swprintf(buf, ARRAYSIZE(buf), L"in %lldd", static_cast<long long>(days));
    }
    return buf;
}

void CalendarService::reloadIcsFromDisk() {
    std::vector<CalendarEvent> parsed;
    bool hasFile = false;
    uint64_t writeTime = 0;

    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (GetFileAttributesExW(m_icsPath.c_str(), GetFileExInfoStandard, &fad)) {
        hasFile = true;
        ULARGE_INTEGER uli{};
        uli.LowPart = fad.ftLastWriteTime.dwLowDateTime;
        uli.HighPart = fad.ftLastWriteTime.dwHighDateTime;
        writeTime = uli.QuadPart;

        std::ifstream file(m_icsPath, std::ios::binary);
        if (file.is_open()) {
            std::vector<std::wstring> lines;
            std::string rawLine;
            while (std::getline(file, rawLine)) {
                if (!rawLine.empty() && rawLine.back() == '\r') rawLine.pop_back();
                std::wstring wline = utf8ToWide(rawLine);
                if (!wline.empty() && (wline[0] == L' ' || wline[0] == L'\t') && !lines.empty()) {
                    lines.back() += wline.substr(1);
                } else {
                    lines.push_back(std::move(wline));
                }
            }

            bool inEvent = false;
            CalendarEvent cur{};
            for (const auto& line : lines) {
                if (line == L"BEGIN:VEVENT") {
                    inEvent = true;
                    cur = CalendarEvent{};
                    continue;
                }
                if (line == L"END:VEVENT") {
                    if (inEvent && !cur.summary.empty() && cur.startEpochSec > 0) {
                        if (cur.endEpochSec <= cur.startEpochSec) {
                            cur.endEpochSec = cur.startEpochSec + (cur.allDay ? 86400 : 1800);
                        }
                        cur.timeRangeLabel = cur.allDay
                            ? L"All Day"
                            : (formatTimeOfDay(cur.startEpochSec) + L" - " + formatTimeOfDay(cur.endEpochSec));
                        parsed.push_back(std::move(cur));
                    }
                    inEvent = false;
                    continue;
                }
                if (!inEvent) continue;

                size_t colon = line.find(L':');
                if (colon == std::wstring::npos) continue;

                std::wstring key = line.substr(0, colon);
                std::wstring val = line.substr(colon + 1);
                size_t semi = key.find(L';');
                std::wstring baseKey = (semi != std::wstring::npos) ? key.substr(0, semi) : key;

                if (baseKey == L"SUMMARY") {
                    cur.summary = trimSpaces(unescapeIcsText(val));
                } else if (baseKey == L"DTSTART") {
                    parseIcsDateTime(val, cur.startEpochSec, cur.allDay);
                } else if (baseKey == L"DTEND") {
                    bool dummyAllDay = false;
                    parseIcsDateTime(val, cur.endEpochSec, dummyAllDay);
                } else if (baseKey == L"LOCATION") {
                    cur.location = trimSpaces(unescapeIcsText(val));
                    if (cur.joinUrl.empty()) cur.joinUrl = extractJoinUrl(cur.location);
                } else if (baseKey == L"DESCRIPTION" || baseKey == L"URL") {
                    if (cur.joinUrl.empty()) cur.joinUrl = extractJoinUrl(unescapeIcsText(val));
                }
            }
        }
    }

    m_hasFile = hasFile;
    m_lastFileWriteTime = writeTime;

    std::lock_guard<std::mutex> lock(m_mutex);
    m_icsEvents = std::move(parsed);
}

void CalendarService::rebuildSnapshotLocked(int64_t nowSec) {
    CalendarSnapshot snap;
    snap.hasFile = m_hasFile;
    snap.icsPath = m_icsPath;
    snap.googleSignedIn = m_google.isSignedIn();
    snap.googleAuthInProgress = m_authInProgress.load();
    snap.googleSyncing = m_syncInProgress.load();
    snap.statusText = m_statusText;

    // Merge local .ics events and Google Calendar events
    std::vector<CalendarEvent> combined;
    combined.reserve(m_icsEvents.size() + m_googleEvents.size());
    combined.insert(combined.end(), m_icsEvents.begin(), m_icsEvents.end());
    combined.insert(combined.end(), m_googleEvents.begin(), m_googleEvents.end());

    std::sort(combined.begin(), combined.end(),
              [](const CalendarEvent& a, const CalendarEvent& b) {
                  return a.startEpochSec < b.startEpochSec;
              });

    const int64_t horizonSec = nowSec + 7LL * 86400LL;
    for (auto& ev : combined) {
        if (ev.endEpochSec <= nowSec) continue;
        if (ev.startEpochSec > horizonSec) break;

        ev.countdownLabel = formatCountdown(nowSec, ev, ev.isLive, ev.minutesUntilStart);
        snap.upcomingEvents.push_back(ev);
        if (snap.upcomingEvents.size() >= 4) break;
    }

    if (!snap.upcomingEvents.empty()) {
        snap.hasUpcoming = true;
        snap.nextEvent = snap.upcomingEvents.front();

        if (!snap.nextEvent.isLive &&
            snap.nextEvent.minutesUntilStart > 0 &&
            snap.nextEvent.minutesUntilStart <= 5 &&
            snap.nextEvent.startEpochSec != m_lastRemindedStartSec) {
            m_lastRemindedStartSec = snap.nextEvent.startEpochSec;
            m_toastTitle = snap.nextEvent.summary;
            m_toastStatus = snap.nextEvent.countdownLabel;
            m_hasPendingToast = true;
            MessageBeep(MB_ICONASTERISK);
        }
    }

    m_snapshot = std::move(snap);
}

bool CalendarService::tick(bool forceReload) {
    bool fileChanged = forceReload;
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (GetFileAttributesExW(m_icsPath.c_str(), GetFileExInfoStandard, &fad)) {
        ULARGE_INTEGER uli{};
        uli.LowPart = fad.ftLastWriteTime.dwLowDateTime;
        uli.HighPart = fad.ftLastWriteTime.dwHighDateTime;
        if (!m_hasFile || uli.QuadPart != m_lastFileWriteTime) {
            fileChanged = true;
        }
    } else if (m_hasFile) {
        fileChanged = true;
    }

    // Periodic Google Calendar sync every 5 minutes when signed in
    if (m_google.isSignedIn() && !m_authInProgress.load() && !m_syncInProgress.load()) {
        uint64_t nowMs = GetTickCount64();
        if (forceReload || m_lastGoogleSyncMs == 0 || (nowMs - m_lastGoogleSyncMs) >= kGoogleSyncIntervalMs) {
            triggerGoogleSync();
        }
    }

    bool dirty = m_dirty.exchange(false);
    int64_t nowSec = currentLocalEpochSec();
    int64_t nowMin = nowSec / 60;

    if (!fileChanged && !dirty && nowMin == m_lastTickMinute) {
        return false;
    }

    if (fileChanged) {
        reloadIcsFromDisk();
    }
    m_lastTickMinute = nowMin;

    std::lock_guard<std::mutex> lock(m_mutex);
    rebuildSnapshotLocked(nowSec);
    return true;
}

void CalendarService::startGoogleSignIn() {
    if (m_authInProgress.load()) return;

    if (!m_google.hasClientConfig()) {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_statusText = L"Place google_oauth.json in Viz-Notch folder";
            rebuildSnapshotLocked(currentLocalEpochSec());
        }
        openCalendarFolder();
        m_dirty.store(true);
        notifyUi();
        return;
    }

    if (m_authThread.joinable()) m_authThread.join();
    m_cancelFlag.store(false);
    m_authInProgress.store(true);

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_statusText = L"Complete sign-in in your browser...";
        rebuildSnapshotLocked(currentLocalEpochSec());
    }
    m_dirty.store(true);
    notifyUi();

    m_authThread = std::thread([this]() {
        std::wstring err;
        bool ok = m_google.signInInteractive(err, m_cancelFlag);
        m_authInProgress.store(false);

        if (ok) {
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                m_statusText = L"Connected! Syncing events...";
                rebuildSnapshotLocked(currentLocalEpochSec());
            }
            m_dirty.store(true);
            notifyUi();

            // Immediately pull events after sign-in
            m_syncInProgress.store(true);
            std::vector<GoogleCalEventRaw> rawEvents;
            std::wstring fetchErr;
            bool fetched = m_google.fetchUpcomingEvents(rawEvents, fetchErr);
            m_syncInProgress.store(false);
            m_lastGoogleSyncMs = GetTickCount64();

            std::vector<CalendarEvent> converted;
            converted.reserve(rawEvents.size());
            for (auto& r : rawEvents) {
                CalendarEvent ev;
                ev.summary = std::move(r.summary);
                ev.location = std::move(r.location);
                ev.joinUrl = std::move(r.joinUrl);
                ev.startEpochSec = r.startEpochSec;
                ev.endEpochSec = r.endEpochSec;
                ev.allDay = r.allDay;
                ev.timeRangeLabel = ev.allDay
                    ? L"All Day"
                    : (formatTimeOfDay(ev.startEpochSec) + L" - " + formatTimeOfDay(ev.endEpochSec));
                converted.push_back(std::move(ev));
            }

            {
                std::lock_guard<std::mutex> lock(m_mutex);
                if (fetched) {
                    m_googleEvents = std::move(converted);
                    m_statusText.clear();
                } else {
                    m_statusText = fetchErr;
                }
                rebuildSnapshotLocked(currentLocalEpochSec());
            }
        } else {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_statusText = err;
            rebuildSnapshotLocked(currentLocalEpochSec());
        }

        m_dirty.store(true);
        notifyUi();
    });
}

void CalendarService::triggerGoogleSync() {
    if (!m_google.isSignedIn() || m_authInProgress.load() || m_syncInProgress.load()) return;

    if (m_syncThread.joinable()) m_syncThread.join();
    m_syncInProgress.store(true);
    m_lastGoogleSyncMs = GetTickCount64();

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        rebuildSnapshotLocked(currentLocalEpochSec());
    }
    m_dirty.store(true);
    notifyUi();

    m_syncThread = std::thread([this]() {
        std::vector<GoogleCalEventRaw> rawEvents;
        std::wstring err;
        bool ok = m_google.fetchUpcomingEvents(rawEvents, err);

        std::vector<CalendarEvent> converted;
        if (ok) {
            converted.reserve(rawEvents.size());
            for (auto& r : rawEvents) {
                CalendarEvent ev;
                ev.summary = std::move(r.summary);
                ev.location = std::move(r.location);
                ev.joinUrl = std::move(r.joinUrl);
                ev.startEpochSec = r.startEpochSec;
                ev.endEpochSec = r.endEpochSec;
                ev.allDay = r.allDay;
                ev.timeRangeLabel = ev.allDay
                    ? L"All Day"
                    : (formatTimeOfDay(ev.startEpochSec) + L" - " + formatTimeOfDay(ev.endEpochSec));
                converted.push_back(std::move(ev));
            }
        }

        m_syncInProgress.store(false);
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (ok) {
                m_googleEvents = std::move(converted);
                m_statusText.clear();
            } else {
                m_statusText = err;
            }
            rebuildSnapshotLocked(currentLocalEpochSec());
        }

        m_dirty.store(true);
        notifyUi();
    });
}

void CalendarService::signOutGoogle() {
    m_cancelFlag.store(true);
    if (m_authThread.joinable()) m_authThread.join();
    if (m_syncThread.joinable()) m_syncThread.join();
    m_cancelFlag.store(false);

    m_google.signOut();
    m_lastGoogleSyncMs = 0;

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_googleEvents.clear();
        m_statusText.clear();
        rebuildSnapshotLocked(currentLocalEpochSec());
    }
    m_dirty.store(true);
    notifyUi();
}

bool CalendarService::consumeReminderToast(std::wstring& outTitle, std::wstring& outStatus) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_hasPendingToast) return false;
    m_hasPendingToast = false;
    outTitle = m_toastTitle;
    outStatus = m_toastStatus;
    return true;
}

void CalendarService::openCalendarFolder() const {
    size_t slash = m_icsPath.find_last_of(L"\\/");
    std::wstring folder = (slash != std::wstring::npos) ? m_icsPath.substr(0, slash) : L".";
    ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

CalendarSnapshot CalendarService::getSnapshot() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_snapshot;
}