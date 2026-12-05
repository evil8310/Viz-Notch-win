#pragma once
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <queue>
#include <string>
#include <thread>
#include <vector>

constexpr UINT WM_MEDIA_UPDATED = WM_APP + 2;

enum class MediaCommandType {
    TogglePlayPause,
    Next,
    Previous,
    Seek,
    CycleSession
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

    std::vector<uint8_t> artBytes;
    uint64_t artVersion = 0;
};

class MediaController {
public:
    ~MediaController();

    void start(HWND targetHwnd);
    void stop();

    MediaSnapshot getSnapshot() const;
    void sendCommand(MediaCommandType cmd);
    void seekToMs(int64_t positionMs);
    void cycleSession();

private:
    struct PendingCommand {
        MediaCommandType type = MediaCommandType::TogglePlayPause;
        int64_t argMs = 0;
    };

    void workerLoop();
    void enqueueCommand(PendingCommand cmd);

    HWND m_hwnd = nullptr;
    HANDLE m_stopEvent = nullptr;
    HANDLE m_wakeEvent = nullptr;
    std::atomic<bool> m_running{ false };
    std::thread m_worker;

    mutable std::mutex m_snapMutex;
    MediaSnapshot m_snapshot;

    std::mutex m_cmdMutex;
    std::queue<PendingCommand> m_commands;
};