// lyrics_service.cpp

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "lyrics_service.hpp"
#include <winhttp.h>
#include <shlobj.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cwctype>
#include <fstream>
#include <future>
#include <sstream>
#include <vector>

namespace {
    // Set to true if you prefer estimated-timing plain lyrics over "No synced lyrics found"
    constexpr bool kAllowPlainLyricsFallback = false;

    std::string wideToUtf8(const std::wstring& ws) {
        if (ws.empty()) return {};
        int len = WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()),
                                      nullptr, 0, nullptr, nullptr);
        if (len <= 0) return {};
        std::string out(len, '\0');
        WideCharToMultiByte(CP_UTF8, 0, ws.data(), static_cast<int>(ws.size()),
                            out.data(), len, nullptr, nullptr);
        return out;
    }

    std::wstring utf8ToWide(const std::string& s) {
        if (s.empty()) return {};
        int len = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
        if (len <= 0) return {};
        std::wstring out(len, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
        return out;
    }

    std::wstring urlEncodeWide(const std::wstring& ws) {
        std::string utf8 = wideToUtf8(ws);
        std::wstring out;
        out.reserve(utf8.size() * 3);
        const wchar_t* hex = L"0123456789ABCDEF";
        for (unsigned char c : utf8) {
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
                out.push_back(static_cast<wchar_t>(c));
            } else if (c == ' ') {
                out.append(L"%20");
            } else {
                out.push_back(L'%');
                out.push_back(hex[(c >> 4) & 0xF]);
                out.push_back(hex[c & 0xF]);
            }
        }
        return out;
    }

    std::wstring trimWide(const std::wstring& s) {
        size_t a = 0;
        while (a < s.size() && std::iswspace(s[a])) ++a;
        size_t b = s.size();
        while (b > a && std::iswspace(s[b - 1])) --b;
        return s.substr(a, b - a);
    }

    std::wstring toLowerWide(std::wstring s) {
        for (wchar_t& c : s) c = static_cast<wchar_t>(std::towlower(c));
        return s;
    }

    std::wstring normalizePunct(std::wstring s) {
        for (wchar_t& c : s) {
            if (c == L'\x2018' || c == L'\x2019' || c == L'`') c = L'\'';
            else if (c == L'\x201C' || c == L'\x201D') c = L'"';
            else if (c == L'\x2013' || c == L'\x2014' || c == L'\x2212') c = L'-';
        }
        return s;
    }

    uint64_t fnv1a64(const std::wstring& s) {
        uint64_t h = 14695981039346656037ull;
        for (wchar_t c : s) {
            h ^= static_cast<uint64_t>(c);
            h *= 1099511628211ull;
        }
        return h;
    }

    std::wstring getCacheFilePath(const std::wstring& key) {
        wchar_t appData[MAX_PATH] = {};
        if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_APPDATA, nullptr, 0, appData))) {
            std::wstring base = std::wstring(appData) + L"\\Viz-Notch";
            CreateDirectoryW(base.c_str(), nullptr);
            std::wstring dir = base + L"\\lyrics_cache";
            CreateDirectoryW(dir.c_str(), nullptr);
            wchar_t hexBuf[32] = {};
            std::swprintf(hexBuf, ARRAYSIZE(hexBuf), L"%016llx.lrc",
                          static_cast<unsigned long long>(fnv1a64(toLowerWide(key))));
            return dir + L"\\" + hexBuf;
        }
        return {};
    }

    std::wstring primaryArtist(const std::wstring& artist) {
        std::wstring out = normalizePunct(trimWide(artist));
        std::wstring low = toLowerWide(out);

        for (const wchar_t* suffix : { L" - topic", L" vevo", L"vevo", L" official" }) {
            size_t pos = low.rfind(suffix);
            if (pos != std::wstring::npos && pos > 1 && pos + std::wcslen(suffix) == low.size()) {
                out = trimWide(out.substr(0, pos));
                low = toLowerWide(out);
            }
        }

        for (const wchar_t* sep : { L",", L";", L" feat.", L" feat ", L" ft.", L" ft ", L" & ", L" x ", L" / " }) {
            low = toLowerWide(out);
            size_t pos = low.find(sep);
            if (pos != std::wstring::npos && pos > 1) {
                out = out.substr(0, pos);
            }
        }
        return trimWide(out);
    }

    std::wstring sanitizeTitle(const std::wstring& title) {
        std::wstring src = normalizePunct(title);

        size_t pipePos = src.find(L'|');
        if (pipePos != std::wstring::npos && pipePos > 1) {
            src = src.substr(0, pipePos);
        }

        std::wstring out;
        int parenDepth = 0;
        int bracketDepth = 0;
        for (wchar_t c : src) {
            if (c == L'(') { ++parenDepth; continue; }
            if (c == L')') { if (parenDepth > 0) --parenDepth; continue; }
            if (c == L'[') { ++bracketDepth; continue; }
            if (c == L']') { if (bracketDepth > 0) --bracketDepth; continue; }
            if (parenDepth == 0 && bracketDepth == 0) out.push_back(c);
        }

        for (const wchar_t* feat : { L" feat.", L" feat ", L" ft.", L" ft ", L" featuring " }) {
            std::wstring low = toLowerWide(out);
            size_t pos = low.find(feat);
            if (pos != std::wstring::npos && pos > 1) {
                out = out.substr(0, pos);
            }
        }

        size_t dash = out.find(L" - ");
        if (dash != std::wstring::npos && dash > 1) {
            std::wstring tail = toLowerWide(out.substr(dash + 3));
            for (const wchar_t* kw : { L"remaster", L"feat", L"radio", L"single", L"deluxe",
                                       L"explicit", L"official", L"lyric", L"audio", L"video",
                                       L"version", L"live", L"acoustic", L"slowed", L"reverb",
                                       L"from ", L"bonus", L"clean" }) {
                if (tail.find(kw) != std::wstring::npos) {
                    out = out.substr(0, dash);
                    break;
                }
            }
        }
        return trimWide(out);
    }

    void splitEmbeddedArtistTitle(std::wstring& title, std::wstring& artist) {
        size_t dash = title.find(L" - ");
        if (dash == std::wstring::npos || dash < 2 || dash + 3 >= title.size()) return;

        std::wstring left  = trimWide(title.substr(0, dash));
        std::wstring right = trimWide(title.substr(dash + 3));
        if (left.empty() || right.empty()) return;

        std::wstring lowArtist = toLowerWide(artist);
        std::wstring lowLeft   = toLowerWide(left);

        bool artistLooksGeneric = artist.empty() ||
                                  lowArtist.find(L"youtube") != std::wstring::npos ||
                                  lowArtist.find(L"music") != std::wstring::npos ||
                                  lowArtist.find(L"records") != std::wstring::npos ||
                                  lowArtist.find(L"t-series") != std::wstring::npos ||
                                  lowArtist.find(L"sony") != std::wstring::npos ||
                                  lowArtist.find(L"zee") != std::wstring::npos ||
                                  lowArtist.find(L"vevo") != std::wstring::npos ||
                                  lowArtist.find(lowLeft) != std::wstring::npos ||
                                  lowLeft.find(lowArtist) != std::wstring::npos;

        if (artistLooksGeneric) {
            artist = primaryArtist(left);
            title  = sanitizeTitle(right);
        }
    }

    std::vector<std::wstring> tokenizeAlphaNum(const std::wstring& s) {
        std::vector<std::wstring> words;
        std::wstring cur;
        for (wchar_t c : toLowerWide(normalizePunct(s))) {
            if (std::iswalnum(c)) {
                cur.push_back(c);
            } else if (!cur.empty()) {
                words.push_back(std::move(cur));
                cur.clear();
            }
        }
        if (!cur.empty()) words.push_back(std::move(cur));
        return words;
    }

    bool isArtistStopWord(const std::wstring& w) {
        static const wchar_t* kStop[] = {
            L"the", L"and", L"feat", L"ft", L"with", L"lil", L"big",
            L"dj", L"mc", L"mr", L"ms", L"dr", L"official", L"music", L"band"
        };
        for (const wchar_t* s : kStop) {
            if (w == s) return true;
        }
        return false;
    }

    bool hasVersionConflict(const std::wstring& rawQueryTitle, const std::wstring& rawCandTitle) {
        std::wstring q = toLowerWide(normalizePunct(rawQueryTitle));
        std::wstring c = toLowerWide(normalizePunct(rawCandTitle));
        static const wchar_t* kTags[] = {
            L"remix", L"sped up", L"slowed", L"nightcore", L"acoustic",
            L"live", L"karaoke", L"instrumental", L"cover", L"tribute", L"mashup"
        };
        for (const wchar_t* tag : kTags) {
            bool inQ = (q.find(tag) != std::wstring::npos);
            bool inC = (c.find(tag) != std::wstring::npos);
            if (inC && !inQ) return true;
        }
        return false;
    }

    bool titleMatches(const std::wstring& queryTitle, const std::wstring& candTitle) {
        auto qWords = tokenizeAlphaNum(queryTitle);
        auto cWords = tokenizeAlphaNum(candTitle);
        if (qWords.empty() || cWords.empty()) return false;
        if (qWords == cWords) return true;

        size_t shared = 0;
        for (const auto& qw : qWords) {
            if (std::find(cWords.begin(), cWords.end(), qw) != cWords.end()) {
                ++shared;
            }
        }
        size_t maxCount = std::max(qWords.size(), cWords.size());
        double ratio = static_cast<double>(shared) / static_cast<double>(maxCount);
        return (shared > 0 && ratio >= 0.70);
    }

    bool artistMatches(const std::wstring& queryArtist, const std::wstring& candArtist) {
        if (queryArtist.empty()) return true;
        auto qWords = tokenizeAlphaNum(queryArtist);
        auto cWords = tokenizeAlphaNum(candArtist);
        if (qWords.empty() || cWords.empty()) return false;
        if (qWords == cWords) return true;

        size_t meaningfulQ = 0;
        size_t matched = 0;
        for (const auto& qw : qWords) {
            if (isArtistStopWord(qw) || qw.size() < 2) continue;
            ++meaningfulQ;
            if (std::find(cWords.begin(), cWords.end(), qw) != cWords.end()) {
                ++matched;
            }
        }
        if (meaningfulQ == 0) return qWords == cWords;
        return matched > 0;
    }

    bool extractJsonString(const std::string& json, const std::string& key, std::string& outVal, size_t startPos = 0) {
        std::string needle = "\"" + key + "\"";
        size_t pos = json.find(needle, startPos);
        if (pos == std::string::npos) return false;
        pos = json.find(':', pos + needle.size());
        if (pos == std::string::npos) return false;
        ++pos;
        while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) {
            ++pos;
        }
        if (pos >= json.size() || json[pos] != '"') return false;
        ++pos;

        std::string res;
        while (pos < json.size()) {
            char c = json[pos++];
            if (c == '"') {
                outVal = std::move(res);
                return true;
            }
            if (c == '\\' && pos < json.size()) {
                char esc = json[pos++];
                switch (esc) {
                case '"':  res.push_back('"'); break;
                case '\\': res.push_back('\\'); break;
                case '/':  res.push_back('/'); break;
                case 'n':  res.push_back('\n'); break;
                case 'r':  res.push_back('\r'); break;
                case 't':  res.push_back('\t'); break;
                case 'u':
                    if (pos + 4 <= json.size()) {
                        unsigned int cp = 0;
                        std::sscanf(json.substr(pos, 4).c_str(), "%x", &cp);
                        pos += 4;
                        if (cp < 0x80) {
                            res.push_back(static_cast<char>(cp));
                        } else if (cp < 0x800) {
                            res.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                            res.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        } else {
                            res.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                            res.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                            res.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        }
                    }
                    break;
                default:
                    res.push_back(esc);
                    break;
                }
            } else {
                res.push_back(c);
            }
        }
        return false;
    }

    double extractJsonNumber(const std::string& json, const std::string& key, double fallback, size_t startPos = 0) {
        std::string needle = "\"" + key + "\"";
        size_t pos = json.find(needle, startPos);
        if (pos == std::string::npos) return fallback;
        pos = json.find(':', pos + needle.size());
        if (pos == std::string::npos) return fallback;
        ++pos;
        while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t')) ++pos;
        if (pos >= json.size()) return fallback;
        char* endPtr = nullptr;
        double val = std::strtod(json.c_str() + pos, &endPtr);
        return (endPtr && endPtr > json.c_str() + pos) ? val : fallback;
    }

    std::vector<std::string> splitJsonObjects(const std::string& json, size_t startPos = 0) {
        std::vector<std::string> objs;
        bool inStr = false;
        bool esc = false;
        int depth = 0;
        size_t objStart = std::string::npos;

        for (size_t i = startPos; i < json.size(); ++i) {
            char c = json[i];
            if (inStr) {
                if (esc) esc = false;
                else if (c == '\\') esc = true;
                else if (c == '"') inStr = false;
                continue;
            }
            if (c == '"') {
                inStr = true;
            } else if (c == '{') {
                if (depth == 0) objStart = i;
                ++depth;
            } else if (c == '}') {
                --depth;
                if (depth == 0 && objStart != std::string::npos) {
                    objs.push_back(json.substr(objStart, i - objStart + 1));
                    objStart = std::string::npos;
                }
            } else if (c == ']' && depth == 0 && !objs.empty()) {
                break;
            }
        }
        return objs;
    }

    void buildWordsForLine(LyricLine& line) {
        line.words.clear();
        std::wistringstream iss(line.text);
        std::wstring tok;
        std::vector<std::wstring> tokens;
        while (iss >> tok) tokens.push_back(tok);
        if (tokens.empty()) {
            line.vocalEndMs = line.startMs;
            return;
        }

        int64_t rawSpan = std::max<int64_t>(320, line.endMs - line.startMs);

        double totalWeight = 0.0;
        std::vector<double> weights(tokens.size(), 1.0);
        int64_t estimatedVocalMs = 280;
        for (size_t i = 0; i < tokens.size(); ++i) {
            weights[i] = 1.0 + static_cast<double>(tokens[i].size()) * 0.35;
            totalWeight += weights[i];
            estimatedVocalMs += 260 + static_cast<int64_t>(tokens[i].size()) * 42;
        }

        int64_t maxActiveSpan = static_cast<int64_t>(static_cast<double>(rawSpan) * 0.90);
        int64_t minVocal = std::min<int64_t>(320, std::min<int64_t>(rawSpan, maxActiveSpan));
        int64_t maxVocal = std::max<int64_t>(minVocal, maxActiveSpan);
        int64_t vocalSpan = std::clamp<int64_t>(estimatedVocalMs, minVocal, maxVocal);
        line.vocalEndMs = std::min(line.endMs, line.startMs + vocalSpan);

        double cursor = static_cast<double>(line.startMs);
        for (size_t i = 0; i < tokens.size(); ++i) {
            double wSpan = (weights[i] / totalWeight) * static_cast<double>(vocalSpan);
            LyricWord lw;
            lw.text = tokens[i];
            lw.startMs = static_cast<int64_t>(cursor);
            lw.endMs = (i + 1 == tokens.size())
                ? line.vocalEndMs
                : static_cast<int64_t>(cursor + wSpan);
            line.words.push_back(std::move(lw));
            cursor += wSpan;
        }
    }

    std::vector<LyricLine> parseLrcLines(const std::wstring& lrc, int64_t durationMs) {
        struct RawEntry {
            int64_t startMs = 0;
            std::wstring text;
        };

        std::vector<RawEntry> entries;
        std::wistringstream stream(lrc);
        std::wstring rawLine;
        int64_t lrcOffsetMs = 0;

        while (std::getline(stream, rawLine)) {
            if (!rawLine.empty() && rawLine.back() == L'\r') rawLine.pop_back();
            size_t pos = 0;
            std::vector<int64_t> stamps;

            while (pos < rawLine.size() && rawLine[pos] == L'[') {
                size_t close = rawLine.find(L']', pos + 1);
                if (close == std::string::npos) break;
                std::wstring tag = rawLine.substr(pos + 1, close - pos - 1);

                std::wstring lowTag = toLowerWide(tag);
                if (lowTag.rfind(L"offset:", 0) == 0) {
                    lrcOffsetMs = std::wcstoll(tag.c_str() + 7, nullptr, 10);
                    pos = close + 1;
                    continue;
                }

                int mins = 0, secs = 0, frac = 0;
                wchar_t sep = 0;
                int parsed = std::swscanf(tag.c_str(), L"%d:%d%c%d", &mins, &secs, &sep, &frac);
                if (parsed >= 2 && (sep == L'.' || sep == L':' || sep == 0)) {
                    int64_t ms = static_cast<int64_t>(mins) * 60000 + static_cast<int64_t>(secs) * 1000;
                    if (parsed == 4) {
                        size_t sepPos = tag.find(sep);
                        size_t fracDigits = (sepPos != std::wstring::npos) ? (tag.size() - sepPos - 1) : 2;
                        if (fracDigits == 1) ms += frac * 100;
                        else if (fracDigits == 2) ms += frac * 10;
                        else ms += frac;
                    }
                    stamps.push_back(ms);
                }
                pos = close + 1;
            }

            if (stamps.empty()) continue;
            std::wstring lyricText = trimWide(rawLine.substr(pos));

            std::wstring low = toLowerWide(lyricText);
            if (lyricText == L"\x266A" || lyricText == L"\x266B" || lyricText == L"..." ||
                low == L"(instrumental)" || low == L"[instrumental]" || low == L"instrumental") {
                lyricText.clear();
            }

            for (int64_t st : stamps) {
                entries.push_back({ std::max<int64_t>(0, st - lrcOffsetMs), lyricText });
            }
        }

        std::sort(entries.begin(), entries.end(), [](const RawEntry& a, const RawEntry& b) {
            return a.startMs < b.startMs;
        });

        std::vector<LyricLine> out;
        for (size_t i = 0; i < entries.size(); ++i) {
            if (entries[i].text.empty()) continue;

            LyricLine ll;
            ll.startMs = entries[i].startMs;
            ll.text = entries[i].text;

            if (i + 1 < entries.size()) {
                ll.endMs = std::max(ll.startMs + 350, entries[i + 1].startMs);
            } else {
                int64_t fallbackEnd = (durationMs > ll.startMs)
                    ? durationMs
                    : (ll.startMs + 4500);
                ll.endMs = std::min(ll.startMs + 6000, fallbackEnd);
            }

            buildWordsForLine(ll);
            out.push_back(std::move(ll));
        }
        return out;
    }

    std::vector<LyricLine> parsePlainLines(const std::wstring& plain, int64_t durationMs) {
        std::vector<std::wstring> rawLines;
        std::wistringstream stream(plain);
        std::wstring line;
        while (std::getline(stream, line)) {
            if (!line.empty() && line.back() == L'\r') line.pop_back();
            line = trimWide(line);
            if (line.empty()) continue;
            if (line.front() == L'[' && line.back() == L']') continue;
            rawLines.push_back(std::move(line));
        }
        if (rawLines.empty()) return {};

        const int64_t totalMs = (durationMs > 15000)
            ? durationMs
            : static_cast<int64_t>(rawLines.size()) * 3200;
        const int64_t introMs = std::min<int64_t>(6000, totalMs / 16);
        const int64_t outroMs = std::min<int64_t>(6000, totalMs / 16);
        const int64_t usableMs = std::max<int64_t>(
            static_cast<int64_t>(rawLines.size()) * 800,
            totalMs - introMs - outroMs);

        double totalWeight = 0.0;
        std::vector<double> weights(rawLines.size(), 1.0);
        for (size_t i = 0; i < rawLines.size(); ++i) {
            weights[i] = 1.0 + static_cast<double>(rawLines[i].size()) * 0.06;
            totalWeight += weights[i];
        }

        std::vector<LyricLine> out;
        out.reserve(rawLines.size());
        double cursor = static_cast<double>(introMs);
        for (size_t i = 0; i < rawLines.size(); ++i) {
            double span = (weights[i] / totalWeight) * static_cast<double>(usableMs);
            LyricLine ll;
            ll.startMs = static_cast<int64_t>(cursor);
            ll.endMs   = static_cast<int64_t>(cursor + std::max(500.0, span));
            ll.text    = rawLines[i];
            buildWordsForLine(ll);
            out.push_back(std::move(ll));
            cursor += span;
        }
        return out;
    }

    std::string httpGetHttps(HINTERNET hSession, const std::wstring& host,
                             const std::wstring& path, const wchar_t* extraHeaders = nullptr) {
        std::string body;
        if (!hSession) return body;

        HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0);
        if (hConnect) {
            HINTERNET hRequest = WinHttpOpenRequest(
                hConnect, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
            if (hRequest) {
                if (extraHeaders && extraHeaders[0]) {
                    WinHttpAddRequestHeaders(hRequest, extraHeaders, static_cast<DWORD>(-1L),
                                             WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
                }
                if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                       WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                    WinHttpReceiveResponse(hRequest, nullptr)) {
                    DWORD statusCode = 0;
                    DWORD statusSz = sizeof(statusCode);
                    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                        WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSz, WINHTTP_NO_HEADER_INDEX);
                    if (statusCode == 200) {
                        DWORD avail = 0;
                        while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
                            std::string chunk(avail, '\0');
                            DWORD read = 0;
                            if (WinHttpReadData(hRequest, chunk.data(), avail, &read) && read > 0) {
                                body.append(chunk.data(), read);
                            } else {
                                break;
                            }
                        }
                    }
                }
                WinHttpCloseHandle(hRequest);
            }
            WinHttpCloseHandle(hConnect);
        }
        return body;
    }

    struct LrclibResult {
        std::string syncedLrc;
        std::string plainLyrics;
        double syncedScore = -1e9;
        double plainScore  = -1e9;
    };

    void scoreLrclibResponse(const std::string& resp, const std::wstring& rawTitle,
                             const std::wstring& cleanTitle, const std::wstring& artist,
                             int64_t durationMs, LrclibResult& best) {
        if (resp.empty()) return;
        auto objects = splitJsonObjects(resp);
        if (objects.empty()) return;

        const double targetSec = (durationMs > 1000) ? (static_cast<double>(durationMs) / 1000.0) : -1.0;
        const std::wstring lowTitle  = toLowerWide(cleanTitle);
        const std::wstring lowArtist = toLowerWide(artist);

        for (const auto& obj : objects) {
            std::string synced, plain, tn, an;
            bool hasSynced = extractJsonString(obj, "syncedLyrics", synced) && !synced.empty();
            bool hasPlain  = extractJsonString(obj, "plainLyrics", plain) && !plain.empty();
            if (!hasSynced && !hasPlain) continue;

            extractJsonString(obj, "trackName", tn);
            extractJsonString(obj, "artistName", an);
            double candSec = extractJsonNumber(obj, "duration", -1.0);

            std::wstring rawCandTitle = utf8ToWide(tn);
            if (hasVersionConflict(rawTitle, rawCandTitle)) continue;

            std::wstring candTitle  = toLowerWide(sanitizeTitle(rawCandTitle));
            std::wstring candArtist = toLowerWide(utf8ToWide(an));

            // Hard gates: reject wrong song, wrong artist, or mismatched edit length
            if (!titleMatches(lowTitle, candTitle)) continue;
            if (!artistMatches(lowArtist, candArtist)) continue;
            if (targetSec > 0.0 && candSec > 0.0 && std::fabs(candSec - targetSec) > 10.0) continue;

            double score = 100.0;
            if (targetSec > 0.0 && candSec > 0.0) {
                double diff = std::fabs(candSec - targetSec);
                if (diff <= 2.0) score += 120.0;
                else if (diff <= 5.0) score += 70.0;
                else score += 20.0;
            }
            score += (candTitle == lowTitle) ? 70.0 : 30.0;
            if (!lowArtist.empty()) {
                score += (candArtist == lowArtist) ? 60.0 : 30.0;
            }

            if (hasSynced && score >= 150.0 && score > best.syncedScore) {
                best.syncedScore = score;
                best.syncedLrc = std::move(synced);
            }
            if (hasPlain && score >= 150.0 && score > best.plainScore) {
                best.plainScore = score;
                best.plainLyrics = std::move(plain);
            }
        }
    }

    LrclibResult fetchLrclibWaterfall(HINTERNET hSession, const std::wstring& rawTitle,
                                      const std::wstring& cleanTitle, const std::wstring& artist,
                                      int64_t durationMs) {
        LrclibResult best;

        // 1. Exact lookup
        {
            std::wstring path = L"/api/get?track_name=" + urlEncodeWide(cleanTitle);
            if (!artist.empty()) path += L"&artist_name=" + urlEncodeWide(artist);
            if (durationMs > 1000) path += L"&duration=" + std::to_wstring(durationMs / 1000);
            scoreLrclibResponse(httpGetHttps(hSession, L"lrclib.net", path), rawTitle, cleanTitle, artist, durationMs, best);
            if (!best.syncedLrc.empty() && best.syncedScore >= 200.0) return best;
        }

        // 2. Fuzzy search with title + artist
        {
            std::wstring q = artist.empty() ? cleanTitle : (cleanTitle + L" " + artist);
            std::wstring path = L"/api/search?q=" + urlEncodeWide(q);
            scoreLrclibResponse(httpGetHttps(hSession, L"lrclib.net", path), rawTitle, cleanTitle, artist, durationMs, best);
            if (!best.syncedLrc.empty()) return best;
        }

        // 3. Title-only search (guarded by strict artistMatches + titleMatches)
        if (!artist.empty() && cleanTitle.size() >= 4) {
            std::wstring path = L"/api/search?q=" + urlEncodeWide(cleanTitle);
            scoreLrclibResponse(httpGetHttps(hSession, L"lrclib.net", path), rawTitle, cleanTitle, artist, durationMs, best);
        }

        return best;
    }

    bool netEaseArtistMatches(const std::string& songObj, const std::wstring& lowArtist) {
        if (lowArtist.empty()) return true;
        size_t artKey = songObj.find("\"artists\"");
        if (artKey == std::string::npos) return false;
        size_t arrStart = songObj.find('[', artKey);
        if (arrStart == std::string::npos) return false;

        auto artObjs = splitJsonObjects(songObj, arrStart + 1);
        for (const auto& ao : artObjs) {
            std::string artNameUtf8;
            if (extractJsonString(ao, "name", artNameUtf8, 0)) {
                if (artistMatches(lowArtist, toLowerWide(utf8ToWide(artNameUtf8)))) {
                    return true;
                }
            }
        }
        return false;
    }

    std::string fetchNetEaseSynced(HINTERNET hSession, const std::wstring& rawTitle,
                                   const std::wstring& cleanTitle, const std::wstring& artist,
                                   int64_t durationMs) {
        std::wstring q = artist.empty() ? cleanTitle : (cleanTitle + L" " + artist);
        std::wstring searchPath = L"/api/search/get?s=" + urlEncodeWide(q) + L"&type=1&limit=6";
        const wchar_t* hdr = L"Referer: https://music.163.com/\r\nCookie: appver=1.5.0.75771\r\n";

        std::string searchResp = httpGetHttps(hSession, L"music.163.com", searchPath, hdr);
        if (searchResp.empty()) return {};

        size_t songsKey = searchResp.find("\"songs\"");
        if (songsKey == std::string::npos) return {};
        size_t arrStart = searchResp.find('[', songsKey);
        if (arrStart == std::string::npos) return {};

        auto songObjs = splitJsonObjects(searchResp, arrStart + 1);
        const std::wstring lowTitle  = toLowerWide(cleanTitle);
        const std::wstring lowArtist = toLowerWide(artist);

        int64_t bestId = -1;
        double bestScore = 149.0;

        for (size_t k = 0; k < songObjs.size(); ++k) {
            const auto& obj = songObjs[k];
            double idVal = extractJsonNumber(obj, "id", -1.0, 0);
            if (idVal <= 0.0) continue;

            std::string nameUtf8;
            extractJsonString(obj, "name", nameUtf8, 0);
            std::wstring rawCandName = utf8ToWide(nameUtf8);
            if (hasVersionConflict(rawTitle, rawCandName)) continue;

            std::wstring candName = toLowerWide(sanitizeTitle(rawCandName));
            if (!titleMatches(lowTitle, candName)) continue;
            if (!netEaseArtistMatches(obj, lowArtist)) continue;

            double durMs = extractJsonNumber(obj, "duration", -1.0, 0);
            if (durationMs > 1000 && durMs > 1000.0) {
                double diffSec = std::fabs(durMs - static_cast<double>(durationMs)) / 1000.0;
                if (diffSec > 10.0) continue;
            }

            double score = 150.0 - static_cast<double>(k) * 5.0;
            if (candName == lowTitle) score += 40.0;
            if (durationMs > 1000 && durMs > 1000.0) {
                double diffSec = std::fabs(durMs - static_cast<double>(durationMs)) / 1000.0;
                if (diffSec <= 2.5) score += 80.0;
                else if (diffSec <= 6.0) score += 40.0;
            }

            if (score > bestScore) {
                bestScore = score;
                bestId = static_cast<int64_t>(idVal);
            }
        }
        if (bestId <= 0) return {};

        std::wstring lyrPath = L"/api/song/lyric?id=" + std::to_wstring(bestId) + L"&lv=1&tv=-1";
        std::string lyrResp = httpGetHttps(hSession, L"music.163.com", lyrPath, hdr);
        if (lyrResp.empty()) return {};

        size_t lrcObj = lyrResp.find("\"lrc\"");
        if (lrcObj == std::string::npos) return {};

        std::string lyricStr;
        if (extractJsonString(lyrResp, "lyric", lyricStr, lrcObj) && lyricStr.find('[') != std::string::npos) {
            return lyricStr;
        }
        return {};
    }

    bool loadDiskCache(const std::wstring& key, int64_t durationMs, LyricsSnapshot& out) {
        std::wstring path = getCacheFilePath(key);
        if (path.empty()) return false;
        std::ifstream f(path, std::ios::binary);
        if (!f.is_open()) return false;
        std::string utf8((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (utf8.empty()) return false;

        auto lines = parseLrcLines(utf8ToWide(utf8), durationMs);
        if (lines.empty()) return false;
        out.valid = true;
        out.isSynced = true;
        out.lines = std::move(lines);
        return true;
    }

    void saveDiskCache(const std::wstring& key, const std::string& lrcUtf8) {
        if (lrcUtf8.empty()) return;
        std::wstring path = getCacheFilePath(key);
        if (path.empty()) return;
        std::ofstream f(path, std::ios::binary | std::ios::trunc);
        if (f.is_open()) {
            f.write(lrcUtf8.data(), static_cast<std::streamsize>(lrcUtf8.size()));
        }
    }
}

LyricsService::~LyricsService() {
    stop();
}

void LyricsService::start(HWND notifyHwnd) {
    if (m_running.exchange(true)) return;
    m_notifyHwnd = notifyHwnd;
    m_worker = std::thread(&LyricsService::workerLoop, this);
}

void LyricsService::stop() {
    if (!m_running.exchange(false)) return;
    m_cv.notify_all();
    if (m_worker.joinable()) {
        m_worker.join();
    }
}

void LyricsService::requestTrack(const std::wstring& title, const std::wstring& artist, int64_t durationMs) {
    std::wstring cleanTitle = trimWide(title);
    std::wstring cleanArtist = trimWide(artist);
    if (cleanTitle.empty()) {
        clear();
        return;
    }

    std::wstring key = cleanTitle + L"|" + cleanArtist;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (key == m_activeKey) return;
        m_activeKey = key;

        auto it = m_ramCache.find(toLowerWide(key));
        if (it != m_ramCache.end()) {
            m_snapshot = it->second;
            m_snapshot.isLoading = false;
            m_fetchedGen = ++m_requestGen;
            if (m_notifyHwnd) PostMessageW(m_notifyHwnd, WM_LYRICS_UPDATED, 0, 0);
            return;
        }

        m_pendingTitle = cleanTitle;
        m_pendingArtist = cleanArtist;
        m_pendingDurationMs = durationMs;
        ++m_requestGen;

        m_snapshot = LyricsSnapshot{};
        m_snapshot.isLoading = true;
        m_snapshot.trackKey = key;
        m_snapshot.title = cleanTitle;
        m_snapshot.artist = cleanArtist;
    }
    m_cv.notify_one();
    if (m_notifyHwnd) PostMessageW(m_notifyHwnd, WM_LYRICS_UPDATED, 0, 0);
}

void LyricsService::clear() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_activeKey.empty() && !m_snapshot.valid && !m_snapshot.isLoading) return;
        m_activeKey.clear();
        m_pendingTitle.clear();
        m_pendingArtist.clear();
        ++m_requestGen;
        m_snapshot = LyricsSnapshot{};
    }
    if (m_notifyHwnd) PostMessageW(m_notifyHwnd, WM_LYRICS_UPDATED, 0, 0);
}

LyricsSnapshot LyricsService::getSnapshot() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_snapshot;
}

bool LyricsService::fetchBestLyrics(void* sessionPtr, const std::wstring& title,
                                    const std::wstring& artist, int64_t durationMs,
                                    LyricsSnapshot& out) {
    HINTERNET hSession = reinterpret_cast<HINTERNET>(sessionPtr);
    std::wstring key = title + L"|" + artist;

    if (loadDiskCache(key, durationMs, out)) {
        return true;
    }

    std::wstring cleanTitle  = sanitizeTitle(title);
    std::wstring cleanArtist = primaryArtist(artist);
    splitEmbeddedArtistTitle(cleanTitle, cleanArtist);
    if (cleanTitle.empty()) cleanTitle = title;

    auto fLrclib  = std::async(std::launch::async, fetchLrclibWaterfall, hSession, title, cleanTitle, cleanArtist, durationMs);
    auto fNetEase = std::async(std::launch::async, fetchNetEaseSynced, hSession, title, cleanTitle, cleanArtist, durationMs);

    LrclibResult lrcRes = fLrclib.get();
    std::string chosenSynced = lrcRes.syncedLrc;
    if (chosenSynced.empty()) {
        chosenSynced = fNetEase.get();
    }

    if (!chosenSynced.empty()) {
        auto lines = parseLrcLines(utf8ToWide(chosenSynced), durationMs);
        if (!lines.empty()) {
            saveDiskCache(key, chosenSynced);
            out.valid = true;
            out.isSynced = true;
            out.lines = std::move(lines);
            return true;
        }
    }

    if (kAllowPlainLyricsFallback && !lrcRes.plainLyrics.empty()) {
        auto lines = parsePlainLines(utf8ToWide(lrcRes.plainLyrics), durationMs);
        if (!lines.empty()) {
            out.valid = true;
            out.isSynced = false;
            out.lines = std::move(lines);
            return true;
        }
    }

    return false;
}

void LyricsService::workerLoop() {
    HINTERNET hSession = WinHttpOpen(
        L"Viz-Notch/1.0.3 (https://github.com/evil8310/Viz-Notch-win)",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (hSession) {
        WinHttpSetTimeouts(hSession, 5000, 5000, 7000, 8000);
    }

    while (m_running.load()) {
        uint64_t gen = 0;
        std::wstring title, artist, key;
        int64_t dur = 0;

        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_cv.wait(lock, [&]() {
                return !m_running.load() || (m_requestGen != m_fetchedGen && !m_pendingTitle.empty());
            });
            if (!m_running.load()) break;

            gen = m_requestGen;
            title = m_pendingTitle;
            artist = m_pendingArtist;
            dur = m_pendingDurationMs;
            key = m_activeKey;
        }

        LyricsSnapshot result;
        result.trackKey = key;
        result.title = title;
        result.artist = artist;
        fetchBestLyrics(hSession, title, artist, dur, result);
        result.isLoading = false;

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_fetchedGen = gen;
            if (result.valid) {
                m_ramCache[toLowerWide(key)] = result;
            }
            if (m_activeKey == key) {
                m_snapshot = std::move(result);
            }
        }
        if (m_notifyHwnd) PostMessageW(m_notifyHwnd, WM_LYRICS_UPDATED, 0, 0);
    }

    if (hSession) WinHttpCloseHandle(hSession);
}