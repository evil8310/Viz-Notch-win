#include "media.hpp"

#include <algorithm>
#include <chrono>
#include <cwchar>
#include <cwctype>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>

using namespace winrt;
using namespace Windows::Media::Control;
using namespace Windows::Storage::Streams;

namespace {
    std::wstring friendlyAppName(const std::wstring& rawAumid) {
        if (rawAumid.empty()) return L"";

        std::wstring lower = rawAumid;
        std::transform(lower.begin(), lower.end(), lower.begin(),
            [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });

        if (lower.find(L"spotify") != std::wstring::npos) return L"Spotify";
        if (lower.find(L"ytmdesktop") != std::wstring::npos ||
            lower.find(L"youtube music") != std::wstring::npos ||
            lower.find(L"youtubemusic") != std::wstring::npos ||
            lower.find(L"cinhimbnkkaeohfgghhklpknlkffjgod") != std::wstring::npos) {
            return L"YouTube Music";
        }
        if (lower.find(L"firefox") != std::wstring::npos ||
            lower.find(L"308046b0af4a39cb") != std::wstring::npos) return L"Firefox";
        if (lower.find(L"chrome") != std::wstring::npos) return L"Chrome";
        if (lower.find(L"msedge") != std::wstring::npos ||
            lower.find(L"edge") != std::wstring::npos) return L"Edge";
        if (lower.find(L"brave") != std::wstring::npos) return L"Brave";
        if (lower.find(L"opera") != std::wstring::npos) return L"Opera";
        if (lower.find(L"applemusic") != std::wstring::npos) return L"Apple Music";
        if (lower.find(L"vlc") != std::wstring::npos) return L"VLC";
        if (lower.find(L"zunemusic") != std::wstring::npos ||
            lower.find(L"mediaplayer") != std::wstring::npos) return L"Media Player";
        if (lower.find(L"tidal") != std::wstring::npos) return L"TIDAL";

        std::wstring name = rawAumid;
        if (auto slash = name.find_last_of(L"\\/"); slash != std::wstring::npos) {
            name = name.substr(slash + 1);
        }
        if (auto bang = name.find(L'!'); bang != std::wstring::npos) {
            name = name.substr(0, bang);
        }
        if (auto underscore = name.find(L'_'); underscore != std::wstring::npos) {
            name = name.substr(0, underscore);
        }
        if (name.size() > 4 && _wcsicmp(name.c_str() + name.size() - 4, L".exe") == 0) {
            name.resize(name.size() - 4);
        }
        return name;
    }
}

MediaController::~MediaController() {
    stop();
}

void MediaController::start(HWND notifyHwnd) {
    if (m_running.exchange(true)) return;
    m_notifyHwnd = notifyHwnd;
    m_worker = std::thread(&MediaController::workerLoop, this);
}

void MediaController::stop() {
    if (!m_running.exchange(false)) return;
    {
        std::lock_guard<std::mutex> lock(m_wakeMutex);
        m_needsRefresh = true;
    }
    m_wakeCv.notify_all();
    if (m_worker.joinable()) {
        m_worker.join();
    }
}

MediaSnapshot MediaController::getSnapshot() const {
    std::lock_guard<std::mutex> lock(m_dataMutex);
    return m_snapshot;
}

void MediaController::sendCommand(MediaCommandType type) {
    {
        std::lock_guard<std::mutex> lock(m_wakeMutex);
        m_commands.push(MediaCommand{ type, 0 });
    }
    m_wakeCv.notify_one();
}

void MediaController::seekToMs(int64_t positionMs) {
    {
        std::lock_guard<std::mutex> lock(m_wakeMutex);
        m_commands.push(MediaCommand{ MediaCommandType::Seek, std::max<int64_t>(0, positionMs) });
    }
    m_wakeCv.notify_one();
}

void MediaController::cycleSession() {
    sendCommand(MediaCommandType::CycleSession);
}

void MediaController::workerLoop() {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);

    GlobalSystemMediaTransportControlsSessionManager manager{ nullptr };
    GlobalSystemMediaTransportControlsSession currentSession{ nullptr };

    winrt::event_token currentChangedToken{};
    winrt::event_token sessionsChangedToken{};
    winrt::event_token propsChangedToken{};
    winrt::event_token playbackChangedToken{};
    winrt::event_token timelineChangedToken{};

    auto triggerRefresh = [this]() {
        {
            std::lock_guard<std::mutex> lock(m_wakeMutex);
            m_needsRefresh = true;
        }
        m_wakeCv.notify_one();
    };

    auto detachSession = [&]() {
        if (currentSession) {
            try {
                currentSession.MediaPropertiesChanged(propsChangedToken);
                currentSession.PlaybackInfoChanged(playbackChangedToken);
                currentSession.TimelinePropertiesChanged(timelineChangedToken);
            } catch (...) {}
            currentSession = nullptr;
        }
    };

    try {
        manager = GlobalSystemMediaTransportControlsSessionManager::RequestAsync().get();
        currentChangedToken = manager.CurrentSessionChanged(
            [triggerRefresh](auto&&, auto&&) { triggerRefresh(); });
        sessionsChangedToken = manager.SessionsChanged(
            [triggerRefresh](auto&&, auto&&) { triggerRefresh(); });
    } catch (...) {
        winrt::uninit_apartment();
        return;
    }

    uint64_t artVersionCounter = 0;
    std::wstring lastArtKey;
    std::wstring pinnedSessionAumid;
    bool firstRun = true;

    auto resolveActiveSession = [&](int& outCount, int& outIndex) -> GlobalSystemMediaTransportControlsSession {
        outCount = 0;
        outIndex = 0;
        try {
            auto sessions = manager.GetSessions();
            outCount = static_cast<int>(sessions.Size());
            if (outCount == 0) {
                pinnedSessionAumid.clear();
                return nullptr;
            }

            if (!pinnedSessionAumid.empty()) {
                for (int i = 0; i < outCount; ++i) {
                    auto s = sessions.GetAt(i);
                    if (std::wstring(s.SourceAppUserModelId().c_str()) == pinnedSessionAumid) {
                        outIndex = i;
                        return s;
                    }
                }
                pinnedSessionAumid.clear();
            }

            auto defaultSession = manager.GetCurrentSession();
            if (defaultSession) {
                std::wstring defId = defaultSession.SourceAppUserModelId().c_str();
                for (int i = 0; i < outCount; ++i) {
                    if (std::wstring(sessions.GetAt(i).SourceAppUserModelId().c_str()) == defId) {
                        outIndex = i;
                        break;
                    }
                }
                return defaultSession;
            }
            return sessions.GetAt(0);
        } catch (...) {
            return nullptr;
        }
    };

    while (m_running.load()) {
        std::queue<MediaCommand> pendingCmds;
        bool doRefresh = firstRun;
        firstRun = false;

        if (!doRefresh) {
            std::unique_lock<std::mutex> lock(m_wakeMutex);
            m_wakeCv.wait(lock, [&]() {
                return !m_running.load() || m_needsRefresh || !m_commands.empty();
            });
            if (!m_running.load()) break;

            doRefresh = m_needsRefresh;
            m_needsRefresh = false;
            std::swap(pendingCmds, m_commands);
        }

        while (!pendingCmds.empty()) {
            MediaCommand cmd = pendingCmds.front();
            pendingCmds.pop();

            try {
                if (cmd.type == MediaCommandType::CycleSession) {
                    auto sessions = manager.GetSessions();
                    int count = static_cast<int>(sessions.Size());
                    if (count > 1) {
                        int curIdx = 0;
                        int dummy = 0;
                        resolveActiveSession(dummy, curIdx);
                        int nextIdx = (curIdx + 1) % count;
                        pinnedSessionAumid = sessions.GetAt(nextIdx).SourceAppUserModelId().c_str();
                        doRefresh = true;
                    }
                    continue;
                }

                int cnt = 0, idx = 0;
                auto session = resolveActiveSession(cnt, idx);
                if (session) {
                    switch (cmd.type) {
                    case MediaCommandType::Previous:
                        session.TrySkipPreviousAsync().get();
                        break;
                    case MediaCommandType::TogglePlayPause:
                        session.TryTogglePlayPauseAsync().get();
                        break;
                    case MediaCommandType::Next:
                        session.TrySkipNextAsync().get();
                        break;
                    case MediaCommandType::Seek:
                        // SMTC expects 100-nanosecond ticks
                        session.TryChangePlaybackPositionAsync(cmd.seekPositionMs * 10000).get();
                        break;
                    case MediaCommandType::CycleSession:
                        break;
                    }
                    doRefresh = true;
                }
            } catch (...) {}
        }

        if (!doRefresh) continue;

        MediaSnapshot nextSnap;
        try {
            int sessionCount = 0;
            int sessionIndex = 0;
            auto session = resolveActiveSession(sessionCount, sessionIndex);
            nextSnap.sessionCount = sessionCount;
            nextSnap.sessionIndex = sessionIndex;

            if (session != currentSession) {
                detachSession();
                currentSession = session;
                if (currentSession) {
                    propsChangedToken = currentSession.MediaPropertiesChanged(
                        [triggerRefresh](auto&&, auto&&) { triggerRefresh(); });
                    playbackChangedToken = currentSession.PlaybackInfoChanged(
                        [triggerRefresh](auto&&, auto&&) { triggerRefresh(); });
                    timelineChangedToken = currentSession.TimelinePropertiesChanged(
                        [triggerRefresh](auto&&, auto&&) { triggerRefresh(); });
                }
            }

            if (currentSession) {
                auto playback = currentSession.GetPlaybackInfo();
                auto props = currentSession.TryGetMediaPropertiesAsync().get();
                auto timeline = currentSession.GetTimelineProperties();

                nextSnap.title = props.Title().c_str();
                nextSnap.artist = props.Artist().c_str();
                nextSnap.sourceApp = friendlyAppName(currentSession.SourceAppUserModelId().c_str());
                nextSnap.hasMedia = !nextSnap.title.empty() || !nextSnap.artist.empty();
                nextSnap.isPlaying = (playback.PlaybackStatus() ==
                    GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing);

                // Extract timeline duration & position
                auto startMs = std::chrono::duration_cast<std::chrono::milliseconds>(timeline.StartTime()).count();
                auto endMs = std::chrono::duration_cast<std::chrono::milliseconds>(timeline.EndTime()).count();
                auto posMs = std::chrono::duration_cast<std::chrono::milliseconds>(timeline.Position()).count();

                int64_t duration = std::max<int64_t>(0, endMs - startMs);
                int64_t relPos = std::max<int64_t>(0, posMs - startMs);

                if (nextSnap.isPlaying && duration > 0) {
                    auto lastUpdated = timeline.LastUpdatedTime();
                    if (lastUpdated.time_since_epoch().count() > 0) {
                        auto driftMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                            winrt::clock::now() - lastUpdated).count();
                        if (driftMs > 0 && driftMs < 3600000) {
                            relPos += driftMs;
                        }
                    }
                }

                nextSnap.durationMs = duration;
                nextSnap.positionMs = (duration > 0) ? std::clamp<int64_t>(relPos, 0, duration) : 0;
                nextSnap.positionUpdatedTickMs = GetTickCount64();

                std::wstring artKey = nextSnap.title + L"|" + nextSnap.artist + L"|" + nextSnap.sourceApp;
                if (artKey != lastArtKey) {
                    lastArtKey = artKey;
                    auto thumbRef = props.Thumbnail();
                    if (thumbRef) {
                        auto stream = thumbRef.OpenReadAsync().get();
                        uint64_t size = stream.Size();
                        if (size > 0 && size < 8 * 1024 * 1024) {
                            DataReader reader(stream.GetInputStreamAt(0));
                            uint32_t loaded = reader.LoadAsync(static_cast<uint32_t>(size)).get();
                            nextSnap.artBytes.resize(loaded);
                            reader.ReadBytes(nextSnap.artBytes);
                        }
                    }
                    nextSnap.artVersion = ++artVersionCounter;
                } else {
                    std::lock_guard<std::mutex> lock(m_dataMutex);
                    nextSnap.artVersion = m_snapshot.artVersion;
                    nextSnap.artBytes = m_snapshot.artBytes;
                }
            } else {
                lastArtKey.clear();
            }
        } catch (...) {}

        {
            std::lock_guard<std::mutex> lock(m_dataMutex);
            m_snapshot = std::move(nextSnap);
        }

        if (m_notifyHwnd) {
            PostMessageW(m_notifyHwnd, WM_MEDIA_UPDATED, 0, 0);
        }
    }

    detachSession();
    try {
        if (manager) {
            manager.CurrentSessionChanged(currentChangedToken);
            manager.SessionsChanged(sessionsChangedToken);
        }
    } catch (...) {}

    winrt::uninit_apartment();
}