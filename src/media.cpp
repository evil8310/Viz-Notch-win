#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "media.hpp"

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>

#include <algorithm>
#include <chrono>
#include <cwctype>

using namespace winrt;
using namespace winrt::Windows::Foundation;
using namespace winrt::Windows::Media::Control;
using namespace winrt::Windows::Storage::Streams;

namespace {
    std::wstring toLowerStr(std::wstring s) {
        std::transform(s.begin(), s.end(), s.begin(),
                       [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
        return s;
    }

    std::wstring friendlySourceApp(const std::wstring& aumid) {
        if (aumid.empty()) return L"Media";
        std::wstring low = toLowerStr(aumid);

        if (low.find(L"spotify") != std::wstring::npos) return L"Spotify";
        if (low.find(L"youtube") != std::wstring::npos ||
            low.find(L"music.youtube") != std::wstring::npos) return L"YouTube Music";
        if (low.find(L"firefox") != std::wstring::npos) return L"Firefox";
        if (low.find(L"chrome") != std::wstring::npos) return L"Chrome";
        if (low.find(L"msedge") != std::wstring::npos ||
            low.find(L"edge") != std::wstring::npos) return L"Edge";
        if (low.find(L"applemusic") != std::wstring::npos ||
            low.find(L"apple.music") != std::wstring::npos ||
            low.find(L"itunes") != std::wstring::npos) return L"Apple Music";
        if (low.find(L"vlc") != std::wstring::npos) return L"VLC";
        if (low.find(L"brave") != std::wstring::npos) return L"Brave";
        if (low.find(L"opera") != std::wstring::npos) return L"Opera";
        if (low.find(L"foobar") != std::wstring::npos) return L"foobar2000";

        // Strip path/package suffix for unknown apps
        std::wstring clean = aumid;
        size_t bang = clean.find(L'!');
        if (bang != std::wstring::npos) clean = clean.substr(0, bang);
        size_t slash = clean.find_last_of(L"\\/");
        if (slash != std::wstring::npos) clean = clean.substr(slash + 1);
        size_t exe = toLowerStr(clean).rfind(L".exe");
        if (exe != std::wstring::npos) clean = clean.substr(0, exe);
        size_t under = clean.find(L'_');
        if (under != std::wstring::npos && under > 2) clean = clean.substr(0, under);

        if (!clean.empty()) {
            clean[0] = static_cast<wchar_t>(std::towupper(clean[0]));
            return clean;
        }
        return L"Media";
    }

    int64_t timeSpanToMs(const TimeSpan& ts) {
        return std::chrono::duration_cast<std::chrono::milliseconds>(ts).count();
    }

    bool isSessionPlaying(const GlobalSystemMediaTransportControlsSession& session) {
        if (!session) return false;
        try {
            if (auto pb = session.GetPlaybackInfo()) {
                return pb.PlaybackStatus() ==
                       GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing;
            }
        } catch (...) {}
        return false;
    }

    std::vector<uint8_t> readThumbnailBytes(const IRandomAccessStreamReference& thumbRef) {
        std::vector<uint8_t> bytes;
        if (!thumbRef) return bytes;
        try {
            auto stream = thumbRef.OpenReadAsync().get();
            if (!stream) return bytes;

            uint64_t size = stream.Size();
            if (size == 0 || size > 10 * 1024 * 1024) return bytes;

            Buffer buf(static_cast<uint32_t>(size));
            auto readBuf = stream.ReadAsync(buf, static_cast<uint32_t>(size),
                                            InputStreamOptions::None).get();
            if (readBuf && readBuf.Length() > 0) {
                const uint8_t* ptr = readBuf.data();
                if (ptr) {
                    bytes.assign(ptr, ptr + readBuf.Length());
                }
            }
        } catch (...) {
            bytes.clear();
        }
        return bytes;
    }
}

MediaController::~MediaController() {
    stop();
}

void MediaController::start(HWND targetHwnd) {
    if (m_running.exchange(true)) return;
    m_hwnd = targetHwnd;
    m_stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    m_wakeEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    m_worker = std::thread(&MediaController::workerLoop, this);
}

void MediaController::stop() {
    if (!m_running.exchange(false)) return;
    if (m_stopEvent) SetEvent(m_stopEvent);
    if (m_worker.joinable()) m_worker.join();
    if (m_stopEvent) {
        CloseHandle(m_stopEvent);
        m_stopEvent = nullptr;
    }
    if (m_wakeEvent) {
        CloseHandle(m_wakeEvent);
        m_wakeEvent = nullptr;
    }
}

MediaSnapshot MediaController::getSnapshot() const {
    std::lock_guard<std::mutex> lock(m_snapMutex);
    return m_snapshot;
}

void MediaController::enqueueCommand(PendingCommand cmd) {
    {
        std::lock_guard<std::mutex> lock(m_cmdMutex);
        m_commands.push(cmd);
    }
    if (m_wakeEvent) SetEvent(m_wakeEvent);
}

void MediaController::sendCommand(MediaCommandType cmd) {
    enqueueCommand({ cmd, 0 });
}

void MediaController::seekToMs(int64_t positionMs) {
    enqueueCommand({ MediaCommandType::Seek, std::max<int64_t>(0, positionMs) });
}

void MediaController::cycleSession() {
    enqueueCommand({ MediaCommandType::CycleSession, 0 });
}

void MediaController::workerLoop() {
    init_apartment(apartment_type::multi_threaded);

    try {
        auto manager = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
        if (!manager) {
            uninit_apartment();
            return;
        }

        std::atomic<bool> needsRefresh{ true };
        std::atomic<bool> mediaPropsDirty{ true };
        int preferredSessionIdx = -1;

        GlobalSystemMediaTransportControlsSession activeSession{ nullptr };
        event_token propsToken{};
        event_token playbackToken{};
        event_token timelineToken{};

        auto detachActiveSession = [&]() {
            if (!activeSession) return;
            try {
                if (propsToken)    activeSession.MediaPropertiesChanged(propsToken);
                if (playbackToken) activeSession.PlaybackInfoChanged(playbackToken);
                if (timelineToken) activeSession.TimelinePropertiesChanged(timelineToken);
            } catch (...) {}
            propsToken = {};
            playbackToken = {};
            timelineToken = {};
            activeSession = nullptr;
        };

        auto attachActiveSession = [&](const GlobalSystemMediaTransportControlsSession& s) {
            if (activeSession == s) return;
            detachActiveSession();
            activeSession = s;
            mediaPropsDirty.store(true, std::memory_order_relaxed);
            if (!activeSession) return;

            try {
                propsToken = activeSession.MediaPropertiesChanged(
                    [&](GlobalSystemMediaTransportControlsSession const&, MediaPropertiesChangedEventArgs const&) {
                        mediaPropsDirty.store(true, std::memory_order_relaxed);
                        needsRefresh.store(true, std::memory_order_relaxed);
                        if (m_wakeEvent) SetEvent(m_wakeEvent);
                    });
                playbackToken = activeSession.PlaybackInfoChanged(
                    [&](GlobalSystemMediaTransportControlsSession const&, PlaybackInfoChangedEventArgs const&) {
                        needsRefresh.store(true, std::memory_order_relaxed);
                        if (m_wakeEvent) SetEvent(m_wakeEvent);
                    });
                timelineToken = activeSession.TimelinePropertiesChanged(
                    [&](GlobalSystemMediaTransportControlsSession const&, TimelinePropertiesChangedEventArgs const&) {
                        needsRefresh.store(true, std::memory_order_relaxed);
                        if (m_wakeEvent) SetEvent(m_wakeEvent);
                    });
            } catch (...) {}
        };

        event_token curChangedToken = manager.CurrentSessionChanged(
            [&](GlobalSystemMediaTransportControlsSessionManager const&, CurrentSessionChangedEventArgs const&) {
                preferredSessionIdx = -1;
                mediaPropsDirty.store(true, std::memory_order_relaxed);
                needsRefresh.store(true, std::memory_order_relaxed);
                if (m_wakeEvent) SetEvent(m_wakeEvent);
            });

        event_token sessionsChangedToken = manager.SessionsChanged(
            [&](GlobalSystemMediaTransportControlsSessionManager const&, SessionsChangedEventArgs const&) {
                needsRefresh.store(true, std::memory_order_relaxed);
                if (m_wakeEvent) SetEvent(m_wakeEvent);
            });

        uint64_t artVersionCounter = 0;
        std::wstring lastArtTrackKey;
        std::vector<uint8_t> cachedArtBytes;

        auto refreshSnapshot = [&]() {
            std::vector<GlobalSystemMediaTransportControlsSession> sessions;
            try {
                auto list = manager.GetSessions();
                if (list) {
                    for (uint32_t i = 0; i < list.Size(); ++i) {
                        if (auto s = list.GetAt(i)) {
                            sessions.push_back(s);
                        }
                    }
                }
            } catch (...) {
                sessions.clear();
            }

            if (sessions.empty()) {
                detachActiveSession();
                preferredSessionIdx = -1;
                bool hadMedia = false;
                {
                    std::lock_guard<std::mutex> lock(m_snapMutex);
                    hadMedia = m_snapshot.hasMedia || !m_snapshot.artBytes.empty();
                    if (hadMedia) {
                        artVersionCounter++;
                        m_snapshot = MediaSnapshot{};
                        m_snapshot.artVersion = artVersionCounter;
                    }
                }
                lastArtTrackKey.clear();
                cachedArtBytes.clear();
                if (hadMedia && m_hwnd) PostMessageW(m_hwnd, WM_MEDIA_UPDATED, 0, 0);
                return;
            }

            // Pick target session: user-cycled -> playing session -> current session -> first
            int chosenIdx = -1;
            if (preferredSessionIdx >= 0 && preferredSessionIdx < static_cast<int>(sessions.size())) {
                chosenIdx = preferredSessionIdx;
            } else {
                GlobalSystemMediaTransportControlsSession curSession{ nullptr };
                try { curSession = manager.GetCurrentSession(); } catch (...) {}

                if (curSession && isSessionPlaying(curSession)) {
                    for (int i = 0; i < static_cast<int>(sessions.size()); ++i) {
                        if (sessions[i] == curSession) { chosenIdx = i; break; }
                    }
                }
                if (chosenIdx < 0) {
                    for (int i = 0; i < static_cast<int>(sessions.size()); ++i) {
                        if (isSessionPlaying(sessions[i])) { chosenIdx = i; break; }
                    }
                }
                if (chosenIdx < 0 && curSession) {
                    for (int i = 0; i < static_cast<int>(sessions.size()); ++i) {
                        if (sessions[i] == curSession) { chosenIdx = i; break; }
                    }
                }
                if (chosenIdx < 0) chosenIdx = 0;
            }

            auto session = sessions[chosenIdx];
            attachActiveSession(session);

            MediaSnapshot next;
            next.hasMedia = true;
            next.sessionCount = static_cast<int>(sessions.size());
            next.sessionIndex = chosenIdx;
            next.isPlaying = isSessionPlaying(session);

            try {
                next.sourceApp = friendlySourceApp(std::wstring(session.SourceAppUserModelId().c_str()));
            } catch (...) {
                next.sourceApp = L"Media";
            }

            // Timeline (null-checked)
            try {
                if (auto tl = session.GetTimelineProperties()) {
                    int64_t startMs = timeSpanToMs(tl.StartTime());
                    int64_t endMs   = timeSpanToMs(tl.EndTime());
                    int64_t posMs   = timeSpanToMs(tl.Position());

                    if (endMs > startMs) {
                        next.durationMs = endMs - startMs;
                        next.positionMs = std::clamp<int64_t>(posMs - startMs, 0, next.durationMs);
                        next.positionUpdatedTickMs = GetTickCount64();
                    }
                }
            } catch (...) {}

            // Media properties & thumbnail (null-checked)
            bool fetchProps = mediaPropsDirty.exchange(false, std::memory_order_relaxed);
            {
                std::lock_guard<std::mutex> lock(m_snapMutex);
                if (!fetchProps && m_snapshot.hasMedia) {
                    next.title = m_snapshot.title;
                    next.artist = m_snapshot.artist;
                    next.artBytes = m_snapshot.artBytes;
                    next.artVersion = m_snapshot.artVersion;
                } else {
                    fetchProps = true;
                }
            }

            if (fetchProps) {
                try {
                    if (auto props = session.TryGetMediaPropertiesAsync().get()) {
                        next.title  = props.Title().c_str();
                        next.artist = props.Artist().c_str();

                        std::wstring trackKey = next.title + L"|" + next.artist + L"|" + next.sourceApp;
                        if (trackKey != lastArtTrackKey || cachedArtBytes.empty()) {
                            std::vector<uint8_t> newArt = readThumbnailBytes(props.Thumbnail());
                            lastArtTrackKey = trackKey;
                            if (newArt != cachedArtBytes) {
                                cachedArtBytes = std::move(newArt);
                                artVersionCounter++;
                            }
                        }
                        next.artBytes = cachedArtBytes;
                        next.artVersion = artVersionCounter;
                    } else {
                        next.artBytes = cachedArtBytes;
                        next.artVersion = artVersionCounter;
                    }
                } catch (...) {
                    next.artBytes = cachedArtBytes;
                    next.artVersion = artVersionCounter;
                }
            }

            // If session has no title and isn't playing, keep hasMedia accurate
            if (next.title.empty() && !next.isPlaying && next.durationMs <= 0) {
                next.hasMedia = false;
            }

            {
                std::lock_guard<std::mutex> lock(m_snapMutex);
                m_snapshot = std::move(next);
            }
            if (m_hwnd) PostMessageW(m_hwnd, WM_MEDIA_UPDATED, 0, 0);
        };

        auto processCommands = [&]() {
            std::queue<PendingCommand> local;
            {
                std::lock_guard<std::mutex> lock(m_cmdMutex);
                std::swap(local, m_commands);
            }

            while (!local.empty()) {
                PendingCommand cmd = local.front();
                local.pop();

                if (cmd.type == MediaCommandType::CycleSession) {
                    try {
                        auto list = manager.GetSessions();
                        int count = list ? static_cast<int>(list.Size()) : 0;
                        if (count > 1) {
                            int curIdx = 0;
                            {
                                std::lock_guard<std::mutex> lock(m_snapMutex);
                                curIdx = m_snapshot.sessionIndex;
                            }
                            preferredSessionIdx = (curIdx + 1) % count;
                            mediaPropsDirty.store(true, std::memory_order_relaxed);
                            needsRefresh.store(true, std::memory_order_relaxed);
                        }
                    } catch (...) {}
                    continue;
                }

                if (!activeSession) continue;
                try {
                    switch (cmd.type) {
                    case MediaCommandType::TogglePlayPause:
                        activeSession.TryTogglePlayPauseAsync().get();
                        break;
                    case MediaCommandType::Next:
                        activeSession.TrySkipNextAsync().get();
                        break;
                    case MediaCommandType::Previous:
                        activeSession.TrySkipPreviousAsync().get();
                        break;
                    case MediaCommandType::Seek:
                        activeSession.TryChangePlaybackPositionAsync(cmd.argMs * 10000LL).get();
                        break;
                    default:
                        break;
                    }
                    needsRefresh.store(true, std::memory_order_relaxed);
                } catch (...) {}
            }
        };

        HANDLE waitHandles[2] = { m_stopEvent, m_wakeEvent };
        refreshSnapshot();

        while (m_running) {
            DWORD waitRes = WaitForMultipleObjects(2, waitHandles, FALSE, 1500);
            if (waitRes == WAIT_OBJECT_0) break; // stopEvent

            processCommands();

            if (waitRes == WAIT_TIMEOUT || needsRefresh.exchange(false, std::memory_order_relaxed)) {
                refreshSnapshot();
            }
        }

        detachActiveSession();
        try {
            if (curChangedToken)      manager.CurrentSessionChanged(curChangedToken);
            if (sessionsChangedToken) manager.SessionsChanged(sessionsChangedToken);
        } catch (...) {}
    } catch (...) {
        // Ignore cleanly if SMTC is unavailable
    }

    uninit_apartment();
}