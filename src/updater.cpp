#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <winhttp.h>
#include <shellapi.h>

#include "updater.hpp"
#include <cstdio>
#include <vector>

namespace {
    std::wstring utf8ToWide(const std::string& s) {
        if (s.empty()) return L"";
        int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
        if (len <= 0) return L"";
        std::wstring out(static_cast<size_t>(len), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), len);
        return out;
    }

    bool extractJsonString(const std::string& json, const std::string& key, std::string& out, size_t startPos = 0) {
        std::string needle = "\"" + key + "\"";
        size_t pos = json.find(needle, startPos);
        if (pos == std::string::npos) return false;
        pos = json.find(':', pos + needle.size());
        if (pos == std::string::npos) return false;
        ++pos;
        while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) ++pos;
        if (pos >= json.size() || json[pos] != '"') return false;
        ++pos;

        std::string raw;
        while (pos < json.size()) {
            if (json[pos] == '\\' && pos + 1 < json.size()) {
                char nxt = json[++pos];
                if (nxt == '/' || nxt == '"' || nxt == '\\') raw.push_back(nxt);
                ++pos;
                continue;
            }
            if (json[pos] == '"') {
                out = std::move(raw);
                return true;
            }
            raw.push_back(json[pos++]);
        }
        return false;
    }

    // Finds the first .exe installer asset URL if present; otherwise returns empty.
    std::string findInstallerAssetUrl(const std::string& json) {
        size_t pos = 0;
        while (true) {
            std::string url;
            size_t found = json.find("\"browser_download_url\"", pos);
            if (found == std::string::npos) break;
            if (extractJsonString(json, "browser_download_url", url, found)) {
                if (url.size() > 4 && url.substr(url.size() - 4) == ".exe") {
                    return url;
                }
            }
            pos = found + 22;
        }
        return "";
    }

    bool parseSemVer(const std::wstring& v, int& maj, int& min, int& pat) {
        maj = min = pat = 0;
        size_t start = 0;
        if (!v.empty() && (v[0] == L'v' || v[0] == L'V')) start = 1;
        return std::swscanf(v.c_str() + start, L"%d.%d.%d", &maj, &min, &pat) >= 2;
    }

    bool httpGetJson(const std::wstring& path, DWORD& outStatus, std::string& outBody) {
        outStatus = 0;
        outBody.clear();

        std::wstring ua = std::wstring(L"Viz-Notch/") + UpdateChecker::kCurrentVersion;
        HINTERNET hSession = WinHttpOpen(ua.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                         WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!hSession) return false;
        WinHttpSetTimeouts(hSession, 6000, 6000, 8000, 8000);

        HINTERNET hConnect = WinHttpConnect(hSession, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0);
        if (!hConnect) { WinHttpCloseHandle(hSession); return false; }

        HINTERNET hReq = WinHttpOpenRequest(hConnect, L"GET", path.c_str(), nullptr,
                                            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            WINHTTP_FLAG_SECURE);
        if (!hReq) { WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession); return false; }

        const wchar_t* hdrs = L"Accept: application/vnd.github+json\r\n";
        bool ok = false;
        if (WinHttpSendRequest(hReq, hdrs, static_cast<DWORD>(wcslen(hdrs)),
                               WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(hReq, nullptr)) {
            DWORD statusSize = sizeof(outStatus);
            WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &outStatus, &statusSize, WINHTTP_NO_HEADER_INDEX);

            DWORD avail = 0;
            while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
                std::string chunk(avail, '\0');
                DWORD read = 0;
                if (WinHttpReadData(hReq, chunk.data(), avail, &read) && read > 0) {
                    outBody.append(chunk.data(), read);
                } else {
                    break;
                }
            }
            ok = true;
        }

        WinHttpCloseHandle(hReq);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return ok;
    }
}

UpdateChecker::UpdateChecker() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_snapshot.currentVersion = kCurrentVersion;
}

UpdateChecker::~UpdateChecker() {
    shutdown();
}

void UpdateChecker::shutdown() {
    m_shutdown.store(true);
    if (m_worker.joinable()) m_worker.join();
}

bool UpdateChecker::isVersionNewer(const std::wstring& latest, const std::wstring& current) {
    int lMaj = 0, lMin = 0, lPat = 0;
    int cMaj = 0, cMin = 0, cPat = 0;
    if (!parseSemVer(latest, lMaj, lMin, lPat) || !parseSemVer(current, cMaj, cMin, cPat)) {
        return false;
    }
    if (lMaj != cMaj) return lMaj > cMaj;
    if (lMin != cMin) return lMin > cMin;
    return lPat > cPat;
}

void UpdateChecker::checkAsync(bool manual) {
    if (m_checking.exchange(true)) return;
    if (m_worker.joinable()) m_worker.join();

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_snapshot.checking = true;
        m_snapshot.wasManual = manual;
        m_snapshot.errorText.clear();
    }

    m_worker = std::thread([this, manual]() {
        std::wstring path = std::wstring(L"/repos/") + kGitHubRepo + L"/releases/latest";
        DWORD status = 0;
        std::string body;
        bool netOk = httpGetJson(path, status, body);

        UpdateSnapshot next;
        next.checking = false;
        next.checked = true;
        next.wasManual = manual;
        next.currentVersion = kCurrentVersion;

        if (!netOk) {
            next.errorText = L"Offline";
        } else if (status == 404) {
            next.errorText = L"No Releases";
        } else if (status != 200) {
            next.errorText = L"HTTP " + std::to_wstring(status);
        } else {
            std::string tag, htmlUrl;
            extractJsonString(body, "tag_name", tag);
            extractJsonString(body, "html_url", htmlUrl);
            std::string assetUrl = findInstallerAssetUrl(body);

            if (!tag.empty()) {
                std::wstring wTag = utf8ToWide(tag);
                if (!wTag.empty() && (wTag[0] == L'v' || wTag[0] == L'V')) {
                    wTag = wTag.substr(1);
                }
                next.latestVersion = wTag;
                next.downloadUrl = utf8ToWide(!assetUrl.empty() ? assetUrl : htmlUrl);
                next.updateAvailable = isVersionNewer(wTag, kCurrentVersion);
            } else {
                next.errorText = L"Invalid Feed";
            }
        }

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_snapshot = std::move(next);
        }

        m_checking.store(false);
        if (!m_shutdown.load() && m_notifyHwnd && IsWindow(m_notifyHwnd)) {
            PostMessageW(m_notifyHwnd, WM_UPDATE_CHECK_DONE, manual ? 1 : 0, 0);
        }
    });
}

void UpdateChecker::openDownloadPage() const {
    std::wstring url;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        url = m_snapshot.downloadUrl;
    }
    if (url.empty()) {
        url = std::wstring(L"https://github.com/") + kGitHubRepo + L"/releases/latest";
    }
    ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

UpdateSnapshot UpdateChecker::getSnapshot() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_snapshot;
}