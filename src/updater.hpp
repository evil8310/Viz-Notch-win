#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>

constexpr UINT WM_UPDATE_CHECK_DONE     = WM_APP + 40; // wParam: 1 = manual check, 0 = startup check
constexpr UINT WM_UPDATE_ACTION_REQ     = WM_APP + 41;
constexpr UINT WM_UPDATE_INSTALL_STATUS = WM_APP + 42; // wParam: 1 = installer launched (exit), 0 = failed

struct UpdateSnapshot {
    bool updateAvailable = false;
    bool isDownloading = false;
    std::wstring latestVersion;
    std::wstring releaseUrl;
    std::wstring installerUrl;
    std::wstring errorText;
};

class UpdateChecker {
public:
    static constexpr const wchar_t* kCurrentVersion = L"1.0.3";
    static constexpr const wchar_t* kGitHubRepo     = L"adrianreeds/Viz-Notch-win"; // Verify exact <owner>/<repo>

    UpdateChecker();
    ~UpdateChecker();

    void setNotifyHwnd(HWND hwnd);
    void checkAsync(bool manual);
    bool downloadAndInstallAsync();
    void openDownloadPage() const;
    UpdateSnapshot getSnapshot() const;
    void shutdown();

private:
    struct SharedState {
        mutable std::mutex mutex;
        std::atomic<HWND> notifyHwnd{ nullptr };
        std::atomic<bool> stopping{ false };
        std::atomic<bool> checking{ false };
        std::atomic<bool> downloading{ false };
        UpdateSnapshot snapshot;
    };

    std::shared_ptr<SharedState> m_state;
};
