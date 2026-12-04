#pragma once
#include <windows.h>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <queue>
#include <string>
#include <thread>
#include <vector>

constexpr UINT WM_MEDIA_UPDATED = WM_APP + 2;

enum class MediaCommandType {
    Previous,
    TogglePlayPause,
    Next,
    Seek,
    CycleSession
};

struct MediaCommand {
    MediaCommandType type = MediaCommandType::TogglePlayPause;
    int64_t seekPositionMs = 0;
};

struct MediaSnapshot {
    bool hasMedia = false;
    bool isPlaying = false;
    std::wstring title;
    std::wstring artist;
    std::wstring sourceApp;

    int64_t durationMs = 0;
    int64_t positionMs = 0;
    uint64_t positionUpdatedTickMs = 0;

    int sessionCount = 0;
    int sessionIndex = 0;

    uint64_t artVersion = 0;
    std::vector<uint8_t> artBytes;
};

class MediaController {
public:
    ~MediaController();

    void start(HWND notifyHwnd);
    void stop();

    MediaSnapshot getSnapshot() const;
    void sendCommand(MediaCommandType type);
    void seekToMs(int64_t positionMs);
    void cycleSession();

private:
    void workerLoop();

    HWND m_notifyHwnd = nullptr;
    std::thread m_worker;
    std::atomic<bool> m_running{ false };

    mutable std::mutex m_dataMutex;
    MediaSnapshot m_snapshot;

    std::mutex m_wakeMutex;
    std::condition_variable m_wakeCv;
    bool m_needsRefresh = false;
    std::queue<MediaCommand> m_commands;
};