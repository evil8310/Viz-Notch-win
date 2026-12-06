#pragma once
#include <windows.h>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

constexpr UINT WM_LYRICS_UPDATED = WM_APP + 21;

struct LyricWord {
    std::wstring text;
    int64_t startMs = 0;
    int64_t endMs = 0;
};

struct LyricLine {
    int64_t startMs = 0;
    int64_t endMs = 0;
    int64_t vocalEndMs = 0; // Estimated end of actual singing before any instrumental gap
    std::wstring text;
    std::vector<LyricWord> words;
};

struct LyricsSnapshot {
    bool valid = false;
    bool isLoading = false;
    bool isSynced = false;
    std::wstring trackKey;
    std::wstring title;
    std::wstring artist;
    std::vector<LyricLine> lines;
};

class LyricsService {
public:
    ~LyricsService();

    void start(HWND notifyHwnd);
    void stop();
    void requestTrack(const std::wstring& title, const std::wstring& artist, int64_t durationMs);
    void clear();
    LyricsSnapshot getSnapshot() const;

private:
    void workerLoop();
    bool fetchBestLyrics(void* hSession, const std::wstring& title, const std::wstring& artist,
                         int64_t durationMs, LyricsSnapshot& out);

    HWND m_notifyHwnd = nullptr;
    std::atomic<bool> m_running{ false };
    std::thread m_worker;

    mutable std::mutex m_mutex;
    std::condition_variable m_cv;
    std::wstring m_pendingTitle;
    std::wstring m_pendingArtist;
    int64_t m_pendingDurationMs = 0;
    uint64_t m_requestGen = 0;
    uint64_t m_fetchedGen = 0;
    std::wstring m_activeKey;

    std::unordered_map<std::wstring, LyricsSnapshot> m_ramCache;
    LyricsSnapshot m_snapshot;
};