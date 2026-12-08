#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>
#include <wincrypt.h>
#include <bcrypt.h>
#include <shlobj.h>
#include <shellapi.h>

#include "google_calendar_auth.hpp"
#include <algorithm>
#include <cstdio>
#include <cwctype>
#include <fstream>
#include <sstream>

namespace {
    constexpr int64_t kTicksPerSecond = 10000000LL;

    int64_t fileTimeToSec(const FILETIME& ft) {
        ULARGE_INTEGER uli{};
        uli.LowPart = ft.dwLowDateTime;
        uli.HighPart = ft.dwHighDateTime;
        return static_cast<int64_t>(uli.QuadPart / kTicksPerSecond);
    }

    std::wstring utf8ToWide(const std::string& s) {
        if (s.empty()) return L"";
        int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
        if (len <= 0) return L"";
        std::wstring out(static_cast<size_t>(len), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), len);
        return out;
    }

    std::string base64UrlEncode(const uint8_t* data, size_t len) {
        static const char kTbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
        std::string out;
        out.reserve(((len + 2) / 3) * 4);
        size_t i = 0;
        while (i + 3 <= len) {
            uint32_t v = (uint32_t(data[i]) << 16) | (uint32_t(data[i + 1]) << 8) | uint32_t(data[i + 2]);
            out.push_back(kTbl[(v >> 18) & 63]);
            out.push_back(kTbl[(v >> 12) & 63]);
            out.push_back(kTbl[(v >> 6) & 63]);
            out.push_back(kTbl[v & 63]);
            i += 3;
        }
        if (i < len) {
            uint32_t v = uint32_t(data[i]) << 16;
            if (i + 1 < len) v |= uint32_t(data[i + 1]) << 8;
            out.push_back(kTbl[(v >> 18) & 63]);
            out.push_back(kTbl[(v >> 12) & 63]);
            if (i + 1 < len) out.push_back(kTbl[(v >> 6) & 63]);
        }
        return out;
    }

    std::string urlEncode(const std::string& s) {
        static const char kHex[] = "0123456789ABCDEF";
        std::string out;
        out.reserve(s.size() * 2);
        for (unsigned char c : s) {
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
                out.push_back(static_cast<char>(c));
            } else {
                out.push_back('%');
                out.push_back(kHex[c >> 4]);
                out.push_back(kHex[c & 15]);
            }
        }
        return out;
    }

    std::string urlDecode(const std::string& s) {
        auto hexVal = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return -1;
        };
        std::string out;
        out.reserve(s.size());
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '%' && i + 2 < s.size()) {
                int hi = hexVal(s[i + 1]), lo = hexVal(s[i + 2]);
                if (hi >= 0 && lo >= 0) {
                    out.push_back(static_cast<char>((hi << 4) | lo));
                    i += 2;
                    continue;
                }
            } else if (s[i] == '+') {
                out.push_back(' ');
                continue;
            }
            out.push_back(s[i]);
        }
        return out;
    }

    bool generateRandomBase64Url(size_t byteCount, std::string& out) {
        std::vector<uint8_t> buf(byteCount);
        if (BCryptGenRandom(nullptr, buf.data(), static_cast<ULONG>(buf.size()),
                            BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) {
            return false;
        }
        out = base64UrlEncode(buf.data(), buf.size());
        return true;
    }

    bool sha256Base64Url(const std::string& input, std::string& out) {
        BCRYPT_ALG_HANDLE hAlg = nullptr;
        BCRYPT_HASH_HANDLE hHash = nullptr;
        if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return false;

        DWORD hashObjSize = 0, cbData = 0;
        BCryptGetProperty(hAlg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&hashObjSize),
                          sizeof(DWORD), &cbData, 0);
        std::vector<uint8_t> hashObj(hashObjSize);
        uint8_t digest[32] = {};

        bool ok = false;
        if (BCryptCreateHash(hAlg, &hHash, hashObj.data(), hashObjSize, nullptr, 0, 0) == 0) {
            if (BCryptHashData(hHash, reinterpret_cast<PUCHAR>(const_cast<char*>(input.data())),
                               static_cast<ULONG>(input.size()), 0) == 0 &&
                BCryptFinishHash(hHash, digest, sizeof(digest), 0) == 0) {
                out = base64UrlEncode(digest, sizeof(digest));
                ok = true;
            }
            BCryptDestroyHash(hHash);
        }
        BCryptCloseAlgorithmProvider(hAlg, 0);
        return ok;
    }

    // Minimal WinHTTP helper for HTTPS GET / POST
    bool httpsRequest(const wchar_t* host, const wchar_t* verb, const std::wstring& pathAndQuery,
                      const std::wstring& extraHeaders, const std::string& body,
                      DWORD& outStatus, std::string& outResponse) {
        outStatus = 0;
        outResponse.clear();

        HINTERNET hSession = WinHttpOpen(L"Viz-Notch/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                         WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!hSession) return false;
        WinHttpSetTimeouts(hSession, 8000, 8000, 10000, 10000);

        HINTERNET hConnect = WinHttpConnect(hSession, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
        if (!hConnect) { WinHttpCloseHandle(hSession); return false; }

        HINTERNET hReq = WinHttpOpenRequest(hConnect, verb, pathAndQuery.c_str(), nullptr,
                                            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            WINHTTP_FLAG_SECURE);
        if (!hReq) { WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession); return false; }

        const wchar_t* hdrPtr = extraHeaders.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : extraHeaders.c_str();
        DWORD hdrLen = extraHeaders.empty() ? 0 : static_cast<DWORD>(extraHeaders.size());
        LPVOID bodyPtr = body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(body.data());
        DWORD bodyLen = static_cast<DWORD>(body.size());

        bool ok = false;
        if (WinHttpSendRequest(hReq, hdrPtr, hdrLen, bodyPtr, bodyLen, bodyLen, 0) &&
            WinHttpReceiveResponse(hReq, nullptr)) {
            DWORD statusSize = sizeof(outStatus);
            WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                WINHTTP_HEADER_NAME_BY_INDEX, &outStatus, &statusSize, WINHTTP_NO_HEADER_INDEX);

            DWORD avail = 0;
            while (WinHttpQueryDataAvailable(hReq, &avail) && avail > 0) {
                std::string chunk(avail, '\0');
                DWORD read = 0;
                if (WinHttpReadData(hReq, chunk.data(), avail, &read) && read > 0) {
                    outResponse.append(chunk.data(), read);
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

    // Minimal JSON helpers tailored for Google OAuth & Calendar responses
    std::string unescapeJsonString(const std::string& raw) {
        std::string out;
        out.reserve(raw.size());
        for (size_t i = 0; i < raw.size(); ++i) {
            if (raw[i] == '\\' && i + 1 < raw.size()) {
                char nxt = raw[++i];
                switch (nxt) {
                case '"':  out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/':  out.push_back('/'); break;
                case 'n':  out.push_back(' '); break;
                case 'r':  break;
                case 't':  out.push_back(' '); break;
                case 'u':
                    if (i + 4 < raw.size()) {
                        unsigned int cp = 0;
                        if (std::sscanf(raw.c_str() + i + 1, "%4x", &cp) == 1) {
                            if (cp < 0x80) out.push_back(static_cast<char>(cp));
                            else if (cp < 0x800) {
                                out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                            } else {
                                out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                            }
                            i += 4;
                        }
                    }
                    break;
                default: out.push_back(nxt); break;
                }
            } else {
                out.push_back(raw[i]);
            }
        }
        return out;
    }

    bool extractJsonString(const std::string& json, const std::string& key, std::string& out) {
        std::string needle = "\"" + key + "\"";
        size_t pos = json.find(needle);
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
                raw.push_back(json[pos]);
                raw.push_back(json[pos + 1]);
                pos += 2;
                continue;
            }
            if (json[pos] == '"') {
                out = unescapeJsonString(raw);
                return true;
            }
            raw.push_back(json[pos++]);
        }
        return false;
    }

    bool extractJsonInt(const std::string& json, const std::string& key, int64_t& out) {
        std::string needle = "\"" + key + "\"";
        size_t pos = json.find(needle);
        if (pos == std::string::npos) return false;
        pos = json.find(':', pos + needle.size());
        if (pos == std::string::npos) return false;
        ++pos;
        while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) ++pos;
        char* endPtr = nullptr;
        long long v = std::strtoll(json.c_str() + pos, &endPtr, 10);
        if (endPtr == json.c_str() + pos) return false;
        out = static_cast<int64_t>(v);
        return true;
    }

    bool extractJsonObject(const std::string& json, const std::string& key, std::string& outObj) {
        std::string needle = "\"" + key + "\"";
        size_t pos = json.find(needle);
        if (pos == std::string::npos) return false;
        pos = json.find('{', pos + needle.size());
        if (pos == std::string::npos) return false;

        int depth = 0;
        bool inStr = false;
        for (size_t i = pos; i < json.size(); ++i) {
            char c = json[i];
            if (inStr) {
                if (c == '\\' && i + 1 < json.size()) { ++i; continue; }
                if (c == '"') inStr = false;
            } else {
                if (c == '"') inStr = true;
                else if (c == '{') ++depth;
                else if (c == '}') {
                    if (--depth == 0) {
                        outObj = json.substr(pos, i - pos + 1);
                        return true;
                    }
                }
            }
        }
        return false;
    }

    std::vector<std::string> extractJsonArrayObjects(const std::string& json, const std::string& arrayKey) {
        std::vector<std::string> results;
        std::string needle = "\"" + arrayKey + "\"";
        size_t pos = json.find(needle);
        if (pos == std::string::npos) return results;
        pos = json.find('[', pos + needle.size());
        if (pos == std::string::npos) return results;

        int depth = 0;
        bool inStr = false;
        size_t objStart = std::string::npos;

        for (size_t i = pos + 1; i < json.size(); ++i) {
            char c = json[i];
            if (inStr) {
                if (c == '\\' && i + 1 < json.size()) { ++i; continue; }
                if (c == '"') inStr = false;
            } else {
                if (c == '"') inStr = true;
                else if (c == '{') {
                    if (depth == 0) objStart = i;
                    ++depth;
                } else if (c == '}') {
                    --depth;
                    if (depth == 0 && objStart != std::string::npos) {
                        results.push_back(json.substr(objStart, i - objStart + 1));
                        objStart = std::string::npos;
                    }
                } else if (c == ']' && depth == 0) {
                    break;
                }
            }
        }
        return results;
    }

    // Parses RFC 3339 ("2026-12-08T18:30:00+05:30", "...Z", or "2026-12-08") into local FILETIME seconds
    bool parseRfc3339ToLocalSec(const std::string& iso, int64_t& outLocalSec, bool& outAllDay) {
        outAllDay = false;
        if (iso.size() < 10) return false;

        int yr = 0, mo = 0, dy = 0, hr = 0, mn = 0, sc = 0;
        if (iso.size() == 10) {
            if (std::sscanf(iso.c_str(), "%4d-%2d-%2d", &yr, &mo, &dy) != 3) return false;
            SYSTEMTIME st{};
            st.wYear = static_cast<WORD>(yr);
            st.wMonth = static_cast<WORD>(mo);
            st.wDay = static_cast<WORD>(dy);
            FILETIME ft{};
            if (!SystemTimeToFileTime(&st, &ft)) return false;
            outLocalSec = fileTimeToSec(ft);
            outAllDay = true;
            return true;
        }

        if (std::sscanf(iso.c_str(), "%4d-%2d-%2dT%2d:%2d:%2d", &yr, &mo, &dy, &hr, &mn, &sc) != 6) {
            return false;
        }

        SYSTEMTIME utcSt{};
        utcSt.wYear = static_cast<WORD>(yr);
        utcSt.wMonth = static_cast<WORD>(mo);
        utcSt.wDay = static_cast<WORD>(dy);
        utcSt.wHour = static_cast<WORD>(hr);
        utcSt.wMinute = static_cast<WORD>(mn);
        utcSt.wSecond = static_cast<WORD>(sc);

        FILETIME utcFt{};
        if (!SystemTimeToFileTime(&utcSt, &utcFt)) return false;
        int64_t utcSec = fileTimeToSec(utcFt);

        // Apply timezone offset (+HH:MM or -HH:MM) to normalize to UTC
        size_t tzPos = iso.find_first_of("+-Z", 19);
        if (tzPos != std::string::npos && (iso[tzPos] == '+' || iso[tzPos] == '-')) {
            int tzH = 0, tzM = 0;
            if (std::sscanf(iso.c_str() + tzPos + 1, "%2d:%2d", &tzH, &tzM) == 2) {
                int64_t offsetSec = static_cast<int64_t>(tzH) * 3600LL + static_cast<int64_t>(tzM) * 60LL;
                utcSec += (iso[tzPos] == '+') ? -offsetSec : offsetSec;
            }
        }

        ULARGE_INTEGER uli{};
        uli.QuadPart = static_cast<uint64_t>(std::max<int64_t>(0, utcSec)) * kTicksPerSecond;
        utcFt.dwLowDateTime = uli.LowPart;
        utcFt.dwHighDateTime = uli.HighPart;

        FileTimeToSystemTime(&utcFt, &utcSt);
        SYSTEMTIME localSt{};
        if (!SystemTimeToTzSpecificLocalTime(nullptr, &utcSt, &localSt)) {
            localSt = utcSt;
        }

        FILETIME localFt{};
        if (!SystemTimeToFileTime(&localSt, &localFt)) return false;
        outLocalSec = fileTimeToSec(localFt);
        return true;
    }

    std::string formatUtcIsoOffsetDays(int daysOffset) {
        SYSTEMTIME st{};
        GetSystemTime(&st);
        FILETIME ft{};
        SystemTimeToFileTime(&st, &ft);
        int64_t sec = fileTimeToSec(ft) + static_cast<int64_t>(daysOffset) * 86400LL;
        ULARGE_INTEGER uli{};
        uli.QuadPart = static_cast<uint64_t>(std::max<int64_t>(0, sec)) * kTicksPerSecond;
        ft.dwLowDateTime = uli.LowPart;
        ft.dwHighDateTime = uli.HighPart;
        FileTimeToSystemTime(&ft, &st);

        char buf[32] = {};
        std::snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02dZ",
                      st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
        return buf;
    }

    std::wstring extractMeetingUrl(const std::wstring& text) {
        const wchar_t* prefixes[] = {
            L"https://meet.google.com/",
            L"https://zoom.us/",
            L"https://teams.microsoft.com/",
            L"https://webex.com/"
        };
        for (const wchar_t* p : prefixes) {
            size_t pos = text.find(p);
            if (pos == std::wstring::npos) continue;
            size_t end = pos;
            while (end < text.size() && !std::iswspace(text[end]) &&
                   text[end] != L'<' && text[end] != L'>' && text[end] != L'"') {
                ++end;
            }
            if (end > pos + 10) return text.substr(pos, end - pos);
        }
        return L"";
    }
}

GoogleCalendarClient::GoogleCalendarClient() {
    wchar_t appData[MAX_PATH] = {};
    std::wstring dir = L".";
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, appData))) {
        dir = std::wstring(appData) + L"\\Viz-Notch";
        CreateDirectoryW(dir.c_str(), nullptr);
    }
    m_oauthJsonPath = dir + L"\\google_oauth.json";
    m_tokenBinPath  = dir + L"\\google_token.bin";
}

bool GoogleCalendarClient::hasClientConfig() const {
    OAuthConfig cfg;
    return loadOAuthConfig(cfg);
}

bool GoogleCalendarClient::isSignedIn() const {
    DWORD attr = GetFileAttributesW(m_tokenBinPath.c_str());
    return (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY));
}

bool GoogleCalendarClient::loadOAuthConfig(OAuthConfig& outCfg) const {
    std::ifstream f(m_oauthJsonPath, std::ios::binary);
    if (!f.is_open()) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    std::string content = ss.str();

    return extractJsonString(content, "client_id", outCfg.clientId) &&
           extractJsonString(content, "client_secret", outCfg.clientSecret) &&
           !outCfg.clientId.empty() && !outCfg.clientSecret.empty();
}

bool GoogleCalendarClient::saveRefreshToken(const std::string& token) const {
    DATA_BLOB inBlob{};
    inBlob.pbData = reinterpret_cast<BYTE*>(const_cast<char*>(token.data()));
    inBlob.cbData = static_cast<DWORD>(token.size());

    DATA_BLOB outBlob{};
    if (!CryptProtectData(&inBlob, L"Viz-Notch Google Calendar", nullptr, nullptr,
                          nullptr, CRYPTPROTECT_UI_FORBIDDEN, &outBlob)) {
        return false;
    }

    std::ofstream f(m_tokenBinPath, std::ios::binary | std::ios::trunc);
    bool ok = false;
    if (f.is_open()) {
        f.write(reinterpret_cast<const char*>(outBlob.pbData), outBlob.cbData);
        ok = f.good();
    }
    LocalFree(outBlob.pbData);
    return ok;
}

bool GoogleCalendarClient::loadRefreshToken(std::string& outToken) const {
    outToken.clear();
    std::ifstream f(m_tokenBinPath, std::ios::binary);
    if (!f.is_open()) return false;
    std::vector<BYTE> cipher((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (cipher.empty()) return false;

    DATA_BLOB inBlob{ static_cast<DWORD>(cipher.size()), cipher.data() };
    DATA_BLOB outBlob{};
    if (!CryptUnprotectData(&inBlob, nullptr, nullptr, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &outBlob)) {
        return false;
    }

    outToken.assign(reinterpret_cast<const char*>(outBlob.pbData), outBlob.cbData);
    SecureZeroMemory(outBlob.pbData, outBlob.cbData);
    LocalFree(outBlob.pbData);
    return !outToken.empty();
}

void GoogleCalendarClient::signOut() {
    DeleteFileW(m_tokenBinPath.c_str());
    m_accessToken.clear();
    m_accessTokenExpiryMs = 0;
}

bool GoogleCalendarClient::signInInteractive(std::wstring& outError, std::atomic<bool>& cancelFlag) {
    outError.clear();
    OAuthConfig cfg;
    if (!loadOAuthConfig(cfg)) {
        outError = L"Place google_oauth.json in %LOCALAPPDATA%\\Viz-Notch first.";
        return false;
    }

    std::string verifier, challenge, state;
    if (!generateRandomBase64Url(32, verifier) ||
        !sha256Base64Url(verifier, challenge) ||
        !generateRandomBase64Url(16, state)) {
        outError = L"Failed to generate PKCE security tokens.";
        return false;
    }

    WSADATA wsa{};
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        outError = L"Winsock initialization failed.";
        return false;
    }

    SOCKET listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listenSock == INVALID_SOCKET) {
        WSACleanup();
        outError = L"Failed to create loopback socket.";
        return false;
    }

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0; // Let OS assign an ephemeral free port

    if (bind(listenSock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
        listen(listenSock, 2) != 0) {
        closesocket(listenSock);
        WSACleanup();
        outError = L"Failed to bind local OAuth callback port.";
        return false;
    }

    int addrLen = sizeof(addr);
    getsockname(listenSock, reinterpret_cast<sockaddr*>(&addr), &addrLen);
    int port = ntohs(addr.sin_port);
    std::string redirectUri = "http://127.0.0.1:" + std::to_string(port) + "/callback";

    std::string authUrl =
        "https://accounts.google.com/o/oauth2/v2/auth"
        "?client_id=" + urlEncode(cfg.clientId) +
        "&redirect_uri=" + urlEncode(redirectUri) +
        "&response_type=code"
        "&scope=" + urlEncode("https://www.googleapis.com/auth/calendar.readonly") +
        "&code_challenge=" + urlEncode(challenge) +
        "&code_challenge_method=S256"
        "&access_type=offline"
        "&prompt=consent"
        "&state=" + urlEncode(state);

    std::wstring wAuthUrl = utf8ToWide(authUrl);
    ShellExecuteW(nullptr, L"open", wAuthUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);

    // Wait up to 120 seconds for the browser redirect
    std::string authCode;
    bool gotCallback = false;
    uint64_t deadline = GetTickCount64() + 120000ULL;

    while (!cancelFlag.load() && GetTickCount64() < deadline) {
        fd_set readSet;
        FD_ZERO(&readSet);
        FD_SET(listenSock, &readSet);
        timeval tv{ 0, 250000 }; // 250 ms poll

        int ready = select(0, &readSet, nullptr, nullptr, &tv);
        if (ready > 0 && FD_ISSET(listenSock, &readSet)) {
            SOCKET client = accept(listenSock, nullptr, nullptr);
            if (client != INVALID_SOCKET) {
                char buf[4096] = {};
                int recvd = recv(client, buf, sizeof(buf) - 1, 0);
                if (recvd > 0) {
                    std::string req(buf, static_cast<size_t>(recvd));
                    size_t lineEnd = req.find("\r\n");
                    std::string firstLine = (lineEnd != std::string::npos) ? req.substr(0, lineEnd) : req;

                    auto queryParam = [&](const std::string& key) -> std::string {
                        size_t q = firstLine.find('?');
                        if (q == std::string::npos) return "";
                        size_t sp = firstLine.find(' ', q);
                        std::string qs = firstLine.substr(q + 1, (sp != std::string::npos ? sp - q - 1 : std::string::npos));
                        std::string needle = key + "=";
                        size_t p = qs.find(needle);
                        if (p == std::string::npos) return "";
                        size_t valStart = p + needle.size();
                        size_t amp = qs.find('&', valStart);
                        return urlDecode(qs.substr(valStart, (amp != std::string::npos ? amp - valStart : std::string::npos)));
                    };

                    std::string retState = queryParam("state");
                    std::string retCode  = queryParam("code");
                    bool valid = (retState == state && !retCode.empty());

                    const char* html = valid
                        ? "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\n\r\n"
                          "<html><body style='background:#0e1015;color:#f4f6fa;font-family:Segoe UI,sans-serif;"
                          "display:flex;align-items:center;justify-content:center;height:100vh;margin:0;'>"
                          "<div style='text-align:center'><h2>Viz-Notch Connected</h2>"
                          "<p style='color:#9aa3b2'>Google Calendar is linked. You can close this tab.</p></div></body></html>"
                        : "HTTP/1.1 400 Bad Request\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\n\r\n"
                          "<html><body style='background:#0e1015;color:#f4f6fa;font-family:Segoe UI,sans-serif;"
                          "display:flex;align-items:center;justify-content:center;height:100vh;margin:0;'>"
                          "<div><h2>Sign-in cancelled or failed</h2></div></body></html>";

                    send(client, html, static_cast<int>(std::strlen(html)), 0);
                    closesocket(client);

                    if (valid) {
                        authCode = retCode;
                        gotCallback = true;
                        break;
                    }
                } else {
                    closesocket(client);
                }
            }
        }
    }

    closesocket(listenSock);
    WSACleanup();

    if (!gotCallback || authCode.empty()) {
        outError = cancelFlag.load() ? L"Sign-in cancelled." : L"Timed out waiting for browser sign-in.";
        return false;
    }

    // Exchange authorization code for tokens
    std::string postBody =
        "code=" + urlEncode(authCode) +
        "&client_id=" + urlEncode(cfg.clientId) +
        "&client_secret=" + urlEncode(cfg.clientSecret) +
        "&redirect_uri=" + urlEncode(redirectUri) +
        "&grant_type=authorization_code" +
        "&code_verifier=" + urlEncode(verifier);

    DWORD status = 0;
    std::string resp;
    if (!httpsRequest(L"oauth2.googleapis.com", L"POST", L"/token",
                      L"Content-Type: application/x-www-form-urlencoded\r\n", postBody, status, resp) ||
        status != 200) {
        outError = L"Token exchange failed (HTTP " + std::to_wstring(status) + L").";
        return false;
    }

    std::string accessTok, refreshTok;
    int64_t expiresIn = 3600;
    if (!extractJsonString(resp, "access_token", accessTok)) {
        outError = L"Invalid token response from Google.";
        return false;
    }
    extractJsonInt(resp, "expires_in", expiresIn);

    m_accessToken = accessTok;
    m_accessTokenExpiryMs = GetTickCount64() + static_cast<uint64_t>(std::max<int64_t>(60, expiresIn - 60)) * 1000ULL;

    if (extractJsonString(resp, "refresh_token", refreshTok) && !refreshTok.empty()) {
        saveRefreshToken(refreshTok);
    }
    return true;
}

bool GoogleCalendarClient::ensureAccessToken(const OAuthConfig& cfg, std::wstring& outError) {
    if (!m_accessToken.empty() && GetTickCount64() < m_accessTokenExpiryMs) {
        return true;
    }

    std::string refreshTok;
    if (!loadRefreshToken(refreshTok)) {
        outError = L"Not signed in.";
        return false;
    }

    std::string postBody =
        "client_id=" + urlEncode(cfg.clientId) +
        "&client_secret=" + urlEncode(cfg.clientSecret) +
        "&refresh_token=" + urlEncode(refreshTok) +
        "&grant_type=refresh_token";

    DWORD status = 0;
    std::string resp;
    if (!httpsRequest(L"oauth2.googleapis.com", L"POST", L"/token",
                      L"Content-Type: application/x-www-form-urlencoded\r\n", postBody, status, resp) ||
        status != 200) {
        outError = L"Token refresh failed (HTTP " + std::to_wstring(status) + L").";
        return false;
    }

    std::string accessTok;
    int64_t expiresIn = 3600;
    if (!extractJsonString(resp, "access_token", accessTok)) {
        outError = L"Failed to parse refreshed token.";
        return false;
    }
    extractJsonInt(resp, "expires_in", expiresIn);

    m_accessToken = accessTok;
    m_accessTokenExpiryMs = GetTickCount64() + static_cast<uint64_t>(std::max<int64_t>(60, expiresIn - 60)) * 1000ULL;
    return true;
}

bool GoogleCalendarClient::fetchUpcomingEvents(std::vector<GoogleCalEventRaw>& outEvents, std::wstring& outError) {
    outEvents.clear();
    outError.clear();

    OAuthConfig cfg;
    if (!loadOAuthConfig(cfg)) {
        outError = L"Missing google_oauth.json.";
        return false;
    }
    if (!ensureAccessToken(cfg, outError)) {
        return false;
    }

    std::string timeMin = formatUtcIsoOffsetDays(0);
    std::string timeMax = formatUtcIsoOffsetDays(7);
    std::wstring query =
        L"/calendar/v3/calendars/primary/events?singleEvents=true&orderBy=startTime&maxResults=10"
        L"&timeMin=" + utf8ToWide(urlEncode(timeMin)) +
        L"&timeMax=" + utf8ToWide(urlEncode(timeMax));

    std::wstring authHdr = L"Authorization: Bearer " + utf8ToWide(m_accessToken) + L"\r\n";

    DWORD status = 0;
    std::string resp;
    if (!httpsRequest(L"www.googleapis.com", L"GET", query, authHdr, "", status, resp)) {
        outError = L"Network error reaching Google Calendar.";
        return false;
    }

    if (status == 401) {
        m_accessToken.clear();
        m_accessTokenExpiryMs = 0;
        if (!ensureAccessToken(cfg, outError)) return false;
        authHdr = L"Authorization: Bearer " + utf8ToWide(m_accessToken) + L"\r\n";
        if (!httpsRequest(L"www.googleapis.com", L"GET", query, authHdr, "", status, resp)) {
            outError = L"Network error retrying Google Calendar.";
            return false;
        }
    }

    if (status != 200) {
        outError = L"Google Calendar API error (HTTP " + std::to_wstring(status) + L").";
        return false;
    }

    auto items = extractJsonArrayObjects(resp, "items");
    for (const auto& item : items) {
        std::string evStatus;
        if (extractJsonString(item, "status", evStatus) && evStatus == "cancelled") continue;

        std::string summary, location, description, hangoutLink, startObj, endObj;
        extractJsonString(item, "summary", summary);
        if (summary.empty()) summary = "(No title)";
        extractJsonString(item, "location", location);
        extractJsonString(item, "description", description);
        extractJsonString(item, "hangoutLink", hangoutLink);

        if (!extractJsonObject(item, "start", startObj)) continue;
        std::string startIso, endIso;
        if (!extractJsonString(startObj, "dateTime", startIso)) {
            extractJsonString(startObj, "date", startIso);
        }
        if (extractJsonObject(item, "end", endObj)) {
            if (!extractJsonString(endObj, "dateTime", endIso)) {
                extractJsonString(endObj, "date", endIso);
            }
        }

        GoogleCalEventRaw ev;
        ev.summary = utf8ToWide(summary);
        ev.location = utf8ToWide(location);
        if (!parseRfc3339ToLocalSec(startIso, ev.startEpochSec, ev.allDay)) continue;

        bool dummyAllDay = false;
        if (endIso.empty() || !parseRfc3339ToLocalSec(endIso, ev.endEpochSec, dummyAllDay) ||
            ev.endEpochSec <= ev.startEpochSec) {
            ev.endEpochSec = ev.startEpochSec + (ev.allDay ? 86400 : 1800);
        }

        if (!hangoutLink.empty()) {
            ev.joinUrl = utf8ToWide(hangoutLink);
        } else {
            ev.joinUrl = extractMeetingUrl(ev.location);
            if (ev.joinUrl.empty()) ev.joinUrl = extractMeetingUrl(utf8ToWide(description));
        }

        outEvents.push_back(std::move(ev));
    }

    return true;
}