#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "updater.hpp"
#include <winhttp.h>
#include <urlmon.h>
#include <shellapi.h>
#include <algorithm>
#include <cctype>
#include <cwctype>
#include <fstream>
#include <thread>
#include <tuple>
#include <vector>

namespace {
    std::wstring utf8ToWide(const std::string& s) {
        if (s.empty()) return {};
        int needed = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
        if (needed <= 0) return {};
        std::wstring out(static_cast<size_t>(needed), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), needed);
        return out;
    }

    std::wstring stripLeadingV(const std::wstring& ver) {
        if (!ver.empty() && (ver[0] == L'v' || ver[0] == L'V')) {
            return ver.substr(1);
        }
        return ver;
    }

    std::tuple<int, int, int> parseSemver(const std::wstring& ver) {
        std::wstring s = stripLeadingV(ver);
        int parts[3] = { 0, 0, 0 };
        int idx = 0;
        for (size_t i = 0; i < s.size() && idx < 3; ++i) {
            if (s[i] >= L'0' && s[i] <= L'9') {
                parts[idx] = parts[idx] * 10 + (s[i] - L'0');
            } else if (s[i] == L'.') {
                ++idx;
            } else {
                break;
            }
        }
        return { parts[0], parts[1], parts[2] };
    }

    bool isNewerVersion(const std::wstring& latest, const std::wstring& current) {
        return parseSemver(latest) > parseSemver(current);
    }

    bool extractJsonStringAt(const std::string& json, const std::string& key, size_t startPos,
                             std::string& outVal, size_t& nextPos) {
        std::string needle = "\"" + key + "\"";
        size_t pos = json.find(needle, startPos);
        if (pos == std::string::npos) return false;

        pos = json.find(':', pos + needle.size());
        if (pos == std::string::npos) return false;
        ++pos;
        while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
        if (pos >= json.size() || json[pos] != '"') return false;
        ++pos;

        std::string val;
        while (pos < json.size()) {
            char c = json[pos++];
            if (c == '\\' && pos < json.size()) {
                char esc = json[pos++];
                if (esc == '"' || esc == '\\' || esc == '/') val.push_back(esc);
                else if (esc == 'n') val.push_back('\n');
                else if (esc == 'r') val.push_back('\r');
                else if (esc == 't') val.push_back('\t');
            } else if (c == '"') {
                outVal = std::move(val);
                nextPos = pos;
                return true;
            } else {
                val.push_back(c);
            }
        }
        return false;
    }

    bool endsWithExe(const std::string& url) {
        if (url.size() < 4) return false;
        std::string tail = url.substr(url.size() - 4);
        std::transform(tail.begin(), tail.end(), tail.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return tail == ".exe";
    }

    std::string findExeDownloadUrl(const std::string& json) {
        size_t pos = 0;
        std::string url;
        size_t nextPos = 0;
        while (extractJsonStringAt(json, "browser_download_url", pos, url, nextPos)) {
            if (endsWithExe(url)) return url;
            pos = nextPos;
        }
        return {};
    }

    bool fetchLatestReleaseJson(const std::wstring& repo, std::string& outJson, std::wstring& outErr) {
        std::wstring path = L"/repos/" + repo + L"/releases/latest";

        HINTERNET hSession = WinHttpOpen(
            L"Viz-Notch-Updater/1.0",
            WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
            WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS, 0);
        if (!hSession) {
            outErr = L"Network init failed";
            return false;
        }

        WinHttpSetTimeouts(hSession, 6000, 6000, 8000, 8000);

        HINTERNET hConnect = WinHttpConnect(hSession, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
        if (!hConnect) {
            WinHttpCloseHandle(hSession);
            outErr = L"Cannot reach GitHub";
            return false;
        }

        HINTERNET hRequest = WinHttpOpenRequest(
            hConnect, L"GET", path.c_str(), nullptr,
            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (!hRequest) {
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            outErr = L"Request failed";
            return false;
        }

        const wchar_t* headers = L"Accept: application/vnd.github+json\r\n";
        bool ok = false;
        if (WinHttpSendRequest(hRequest, headers, static_cast<DWORD>(-1L),
                               WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(hRequest, nullptr)) {
            DWORD statusCode = 0;
            DWORD statusSize = sizeof(statusCode);
            WinHttpQueryHeaders(
                hRequest,
                WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX,
                &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);

            if (statusCode == 200) {
                std::string body;
                DWORD avail = 0;
                while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
                    std::vector<char> buf(avail);
                    DWORD read = 0;
                    if (!WinHttpReadData(hRequest, buf.data(), avail, &read) || read == 0) break;
                    body.append(buf.data(), read);
                    if (body.size() > 512 * 1024) break;
                }
                outJson = std::move(body);
                ok = !outJson.empty();
                if (!ok) outErr = L"Empty response";
            } else if (statusCode == 404) {
                outErr = L"No release found";
            } else {
                outErr = L"HTTP " + std::to_wstring(statusCode);
            }
        } else {
            outErr = L"Offline / timeout";
        }

        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return ok;
    }

    bool isValidPeExecutable(const std::wstring& path) {
        std::ifstream f(path, std::ios::binary | std::ios::ate);
        if (!f.is_open()) return false;
        auto size = f.tellg();
        if (size < 100 * 1024) return false; // reject HTML error pages / truncated files
        f.seekg(0, std::ios::beg);
        char magic[2] = {};
        f.read(magic, 2);
        return (magic[0] == 'M' && magic[1] == 'Z');
    }

    void cleanupTempInstaller() {
        wchar_t tempDir[MAX_PATH] = {};
        DWORD len = GetTempPathW(MAX_PATH, tempDir);
        if (len > 0 && len < MAX_PATH) {
            std::wstring path = std::wstring(tempDir) + L"Viz-Notch-Update.exe";
            DeleteFileW(path.c_str());
        }
    }
}

UpdateChecker::UpdateChecker()
    : m_state(std::make_shared<SharedState>()) {
    cleanupTempInstaller();
}

UpdateChecker::~UpdateChecker() {
    shutdown();
}

void UpdateChecker::setNotifyHwnd(HWND hwnd) {
    m_state->notifyHwnd.store(hwnd);
}

void UpdateChecker::shutdown() {
    m_state->stopping.store(true);
    m_state->notifyHwnd.store(nullptr);
}

UpdateSnapshot UpdateChecker::getSnapshot() const {
    std::lock_guard<std::mutex> lock(m_state->mutex);
    return m_state->snapshot;
}

void UpdateChecker::openDownloadPage() const {
    std::wstring url;
    {
        std::lock_guard<std::mutex> lock(m_state->mutex);
        url = !m_state->snapshot.releaseUrl.empty()
            ? m_state->snapshot.releaseUrl
            : (L"https://github.com/" + std::wstring(kGitHubRepo) + L"/releases/latest");
    }
    ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

void UpdateChecker::checkAsync(bool manual) {
    if (m_state->checking.exchange(true)) return;

    auto state = m_state;
    std::thread([state, manual]() {
        std::string json;
        std::wstring err;
        bool ok = fetchLatestReleaseJson(kGitHubRepo, json, err);

        UpdateSnapshot next;
        if (ok) {
            std::string tagUtf8, htmlUrlUtf8;
            size_t nextPos = 0;
            extractJsonStringAt(json, "tag_name", 0, tagUtf8, nextPos);
            extractJsonStringAt(json, "html_url", 0, htmlUrlUtf8, nextPos);
            std::string exeUrlUtf8 = findExeDownloadUrl(json);

            next.latestVersion = stripLeadingV(utf8ToWide(tagUtf8));
            next.releaseUrl    = utf8ToWide(htmlUrlUtf8);
            next.installerUrl  = utf8ToWide(exeUrlUtf8);
            next.updateAvailable = !next.latestVersion.empty() &&
                                   isNewerVersion(next.latestVersion, kCurrentVersion);
        } else {
            next.errorText = err;
        }

        {
            std::lock_guard<std::mutex> lock(state->mutex);
            bool stillDownloading = state->snapshot.isDownloading;
            state->snapshot = std::move(next);
            state->snapshot.isDownloading = stillDownloading;
        }

        state->checking.store(false);

        HWND notify = state->notifyHwnd.load();
        if (notify && !state->stopping.load()) {
            PostMessageW(notify, WM_UPDATE_CHECK_DONE, manual ? 1 : 0, 0);
        }
    }).detach();
}

bool UpdateChecker::downloadAndInstallAsync() {
    if (m_state->downloading.exchange(true)) return false;

    std::wstring url;
    {
        std::lock_guard<std::mutex> lock(m_state->mutex);
        url = m_state->snapshot.installerUrl;
        m_state->snapshot.isDownloading = true;
        m_state->snapshot.errorText.clear();
    }

    if (url.empty()) {
        m_state->downloading.store(false);
        {
            std::lock_guard<std::mutex> lock(m_state->mutex);
            m_state->snapshot.isDownloading = false;
            m_state->snapshot.errorText = L"No installer asset";
        }
        openDownloadPage();
        return false;
    }

    auto state = m_state;
    std::thread([state, url]() {
        wchar_t tempDir[MAX_PATH] = {};
        DWORD len = GetTempPathW(MAX_PATH, tempDir);
        if (len == 0 || len >= MAX_PATH) {
            state->downloading.store(false);
            {
                std::lock_guard<std::mutex> lock(state->mutex);
                state->snapshot.isDownloading = false;
                state->snapshot.errorText = L"TEMP unavailable";
            }
            HWND notify = state->notifyHwnd.load();
            if (notify && !state->stopping.load()) {
                PostMessageW(notify, WM_UPDATE_INSTALL_STATUS, 0, 0);
            }
            return;
        }

        std::wstring destPath = std::wstring(tempDir) + L"Viz-Notch-Update.exe";
        DeleteFileW(destPath.c_str());

        HRESULT hr = URLDownloadToFileW(nullptr, url.c_str(), destPath.c_str(), 0, nullptr);
        if (FAILED(hr) || !isValidPeExecutable(destPath)) {
            DeleteFileW(destPath.c_str());
            state->downloading.store(false);
            {
                std::lock_guard<std::mutex> lock(state->mutex);
                state->snapshot.isDownloading = false;
                state->snapshot.errorText = L"Download failed";
            }
            HWND notify = state->notifyHwnd.load();
            if (notify && !state->stopping.load()) {
                PostMessageW(notify, WM_UPDATE_INSTALL_STATUS, 0, 0);
            }
            return;
        }

        HINSTANCE execRes = ShellExecuteW(
            nullptr,
            L"open",
            destPath.c_str(),
            L"/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /CLOSEAPPLICATIONS /FORCECLOSEAPPLICATIONS",
            nullptr,
            SW_SHOWNORMAL);

        bool launched = (reinterpret_cast<INT_PTR>(execRes) > 32);
        state->downloading.store(false);
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            state->snapshot.isDownloading = false;
            if (!launched) state->snapshot.errorText = L"Launch failed";
        }

        HWND notify = state->notifyHwnd.load();
        if (notify && !state->stopping.load()) {
            PostMessageW(notify, WM_UPDATE_INSTALL_STATUS, launched ? 1 : 0, 0);
        }
    }).detach();

    return true;
}