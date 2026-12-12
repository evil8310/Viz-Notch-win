#pragma once
#include <windows.h>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>

constexpr UINT WM_UPDATE_CHECK_DONE = WM_APP + 32;
constexpr UINT WM_UPDATE_ACTION_REQ = WM_APP + 33;

struct UpdateSnapshot {
    bool checking = false;
    bool checked = false;
    bool updateAvailable = false;
    std::wstring currentVersion;
    std::wstring latestVersion;
    std::wstring downloadUrl;
    std::wstring errorText;
    bool wasManual = false;
};

class UpdateChecker {
public:
    static constexpr const wchar_t* kCurrentVersion = L"1.0.1";
    // Replace with your actual GitHub "owner/repo" before releasing
    static constexpr const wchar_t* kGitHubRepo     = L"YOUR_USERNAME/Viz-Notch-win";

    UpdateChecker();
    ~UpdateChecker();

    void setNotifyHwnd(HWND hwnd) { m_notifyHwnd = hwnd; }

    // Runs a non-blocking check against GitHub Releases API.
    void checkAsync(bool manual);

    // Opens the direct installer asset URL (or release page) in the default browser.
    void openDownloadPage() const;

    void shutdown();
    UpdateSnapshot getSnapshot() const;

private:
    static bool isVersionNewer(const std::wstring& latest, const std::wstring& current);

    HWND m_notifyHwnd = nullptr;
    std::atomic<bool> m_checking{ false };
    std::atomic<bool> m_shutdown{ false };
    std::thread m_worker;

    mutable std::mutex m_mutex;
    UpdateSnapshot m_snapshot;
};
