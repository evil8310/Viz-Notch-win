#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "weather.hpp"
#include <winhttp.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {
    std::wstring utf8ToWide(const std::string& s) {
        if (s.empty()) return L"";
        int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
        if (len <= 0) return L"";
        std::wstring out(static_cast<size_t>(len), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), len);
        return out;
    }

    bool httpGetHttps(const wchar_t* host, const wchar_t* path, std::string& outBody) {
        outBody.clear();
        HINTERNET hSession = WinHttpOpen(
            L"WinNotch/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
            WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!hSession) return false;

        WinHttpSetTimeouts(hSession, 5000, 5000, 5000, 8000);

        HINTERNET hConnect = WinHttpConnect(hSession, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
        if (!hConnect) {
            WinHttpCloseHandle(hSession);
            return false;
        }

        HINTERNET hRequest = WinHttpOpenRequest(
            hConnect, L"GET", path, nullptr, WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
        if (!hRequest) {
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            return false;
        }

        bool ok = false;
        if (WinHttpSendRequest(hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                               WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
            WinHttpReceiveResponse(hRequest, nullptr)) {
            DWORD statusCode = 0;
            DWORD statusSize = sizeof(statusCode);
            WinHttpQueryHeaders(hRequest,
                WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);

            if (statusCode >= 200 && statusCode < 300) {
                DWORD avail = 0;
                while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
                    size_t curSize = outBody.size();
                    outBody.resize(curSize + avail);
                    DWORD read = 0;
                    if (!WinHttpReadData(hRequest, outBody.data() + curSize, avail, &read)) {
                        break;
                    }
                    outBody.resize(curSize + read);
                    if (outBody.size() > 256 * 1024) break;
                }
                ok = !outBody.empty();
            }
        }

        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return ok;
    }

    // Minimal JSON extraction helpers (zero external dependencies)
    bool extractJsonString(const std::string& json, const std::string& key, std::string& outVal, size_t startPos = 0) {
        std::string token = "\"" + key + "\"";
        size_t pos = json.find(token, startPos);
        if (pos == std::string::npos) return false;
        pos = json.find(':', pos + token.size());
        if (pos == std::string::npos) return false;
        pos = json.find('"', pos + 1);
        if (pos == std::string::npos) return false;
        size_t end = json.find('"', pos + 1);
        if (end == std::string::npos) return false;
        outVal = json.substr(pos + 1, end - pos - 1);
        return true;
    }

    bool extractJsonNumber(const std::string& json, const std::string& key, double& outVal, size_t startPos = 0) {
        std::string token = "\"" + key + "\"";
        size_t pos = json.find(token, startPos);
        if (pos == std::string::npos) return false;
        pos = json.find(':', pos + token.size());
        if (pos == std::string::npos) return false;
        ++pos;
        while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '"')) {
            ++pos;
        }
        char* endPtr = nullptr;
        outVal = std::strtod(json.c_str() + pos, &endPtr);
        return endPtr != (json.c_str() + pos);
    }

    bool extractJsonNumberArray(const std::string& json, const std::string& key,
                                std::vector<double>& outArr, size_t startPos = 0) {
        outArr.clear();
        std::string token = "\"" + key + "\"";
        size_t pos = json.find(token, startPos);
        if (pos == std::string::npos) return false;
        size_t open = json.find('[', pos + token.size());
        size_t close = json.find(']', open);
        if (open == std::string::npos || close == std::string::npos) return false;

        const char* p = json.c_str() + open + 1;
        const char* end = json.c_str() + close;
        while (p < end) {
            while (p < end && (*p == ' ' || *p == ',' || *p == '\n' || *p == '\r' || *p == '\t')) ++p;
            if (p >= end) break;
            char* next = nullptr;
            double v = std::strtod(p, &next);
            if (next == p) break;
            outArr.push_back(v);
            p = next;
        }
        return !outArr.empty();
    }

    bool extractJsonStringArray(const std::string& json, const std::string& key,
                                std::vector<std::string>& outArr, size_t startPos = 0) {
        outArr.clear();
        std::string token = "\"" + key + "\"";
        size_t pos = json.find(token, startPos);
        if (pos == std::string::npos) return false;
        size_t open = json.find('[', pos + token.size());
        size_t close = json.find(']', open);
        if (open == std::string::npos || close == std::string::npos) return false;

        size_t i = open + 1;
        while (i < close) {
            size_t q1 = json.find('"', i);
            if (q1 == std::string::npos || q1 >= close) break;
            size_t q2 = json.find('"', q1 + 1);
            if (q2 == std::string::npos || q2 >= close) break;
            outArr.push_back(json.substr(q1 + 1, q2 - q1 - 1));
            i = q2 + 1;
        }
        return !outArr.empty();
    }

    std::wstring wmoCodeToText(int code) {
        if (code == 0) return L"Clear Sky";
        if (code == 1) return L"Mostly Clear";
        if (code == 2) return L"Partly Cloudy";
        if (code == 3) return L"Overcast";
        if (code == 45 || code == 48) return L"Foggy";
        if (code >= 51 && code <= 57) return L"Drizzle";
        if (code >= 61 && code <= 67) return L"Rain";
        if (code >= 71 && code <= 77) return L"Snow";
        if (code >= 80 && code <= 82) return L"Showers";
        if (code >= 85 && code <= 86) return L"Snow Showers";
        if (code >= 95) return L"Thunderstorm";
        return L"Cloudy";
    }

    std::wstring formatHour12(int hour24) {
        int h = hour24 % 12;
        if (h == 0) h = 12;
        wchar_t buf[16] = {};
        std::swprintf(buf, ARRAYSIZE(buf), L"%d %s", h, (hour24 < 12) ? L"AM" : L"PM");
        return buf;
    }
}

WeatherService::~WeatherService() {
    stop();
}

void WeatherService::start(HWND notifyHwnd) {
    if (m_running.exchange(true)) return;
    m_notifyHwnd = notifyHwnd;
    m_worker = std::thread(&WeatherService::workerLoop, this);
}

void WeatherService::stop() {
    m_running = false;
    if (m_worker.joinable()) {
        m_worker.join();
    }
}

WeatherSnapshot WeatherService::getSnapshot() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_snapshot;
}

bool WeatherService::fetchOnce(WeatherSnapshot& out) {
    // 1. Approximate lat/lon & city via GeoJS (HTTPS, no key)
    double lat = 28.6139;
    double lon = 77.2090;
    std::string city = "Local";

    std::string geoBody;
    if (httpGetHttps(L"get.geojs.io", L"/v1/ip/geo.json", geoBody)) {
        double parsedLat = 0.0, parsedLon = 0.0;
        if (extractJsonNumber(geoBody, "latitude", parsedLat) &&
            extractJsonNumber(geoBody, "longitude", parsedLon)) {
            lat = parsedLat;
            lon = parsedLon;
        }
        std::string parsedCity;
        if (extractJsonString(geoBody, "city", parsedCity) && !parsedCity.empty()) {
            city = parsedCity;
        }
    }

    // 2. Fetch current + hourly forecast from Open-Meteo (HTTPS, no key)
    wchar_t path[256] = {};
    std::swprintf(
        path, ARRAYSIZE(path),
        L"/v1/forecast?latitude=%.4f&longitude=%.4f&current=temperature_2m,weather_code,is_day&hourly=temperature_2m,weather_code&forecast_days=2&timezone=auto",
        lat, lon);

    std::string wxBody;
    if (!httpGetHttps(L"api.open-meteo.com", path, wxBody)) {
        return false;
    }

    size_t currentPos = wxBody.find("\"current\"");
    size_t hourlyPos  = wxBody.find("\"hourly\"");
    if (currentPos == std::string::npos || hourlyPos == std::string::npos) {
        return false;
    }

    double curTemp = 0.0, curCode = 0.0, curIsDay = 1.0;
    if (!extractJsonNumber(wxBody, "temperature_2m", curTemp, currentPos)) {
        return false;
    }
    extractJsonNumber(wxBody, "weather_code", curCode, currentPos);
    extractJsonNumber(wxBody, "is_day", curIsDay, currentPos);

    std::vector<std::string> times;
    std::vector<double> temps;
    std::vector<double> codes;
    extractJsonStringArray(wxBody, "time", times, hourlyPos);
    extractJsonNumberArray(wxBody, "temperature_2m", temps, hourlyPos);
    extractJsonNumberArray(wxBody, "weather_code", codes, hourlyPos);

    // Find current local hour index (YYYY-MM-DDTHH:00)
    SYSTEMTIME st = {};
    GetLocalTime(&st);
    char curPrefix[32] = {};
    std::snprintf(curPrefix, sizeof(curPrefix), "%04d-%02d-%02dT%02d",
                  st.wYear, st.wMonth, st.wDay, st.wHour);

    size_t startIdx = 0;
    for (size_t i = 0; i < times.size(); ++i) {
        if (times[i].rfind(curPrefix, 0) == 0) {
            startIdx = i + 1; // Start from the NEXT hour
            break;
        }
    }

    out.valid = true;
    out.isLoading = false;
    out.city = utf8ToWide(city);
    out.currentTempC = static_cast<float>(curTemp);
    out.currentCode = static_cast<int>(std::round(curCode));
    out.isDay = (curIsDay >= 0.5);
    out.conditionText = wmoCodeToText(out.currentCode);
    out.nextHours.clear();

    size_t count = std::min({ times.size(), temps.size(), codes.size() });
    for (size_t i = startIdx; i < count && out.nextHours.size() < 6; ++i) {
        int hour24 = 0;
        if (times[i].size() >= 13) {
            hour24 = std::atoi(times[i].c_str() + 11);
        }
        HourlyWeatherPoint pt;
        pt.hourLabel = formatHour12(hour24);
        pt.tempC = static_cast<float>(temps[i]);
        pt.weatherCode = static_cast<int>(std::round(codes[i]));
        out.nextHours.push_back(std::move(pt));
    }

    return true;
}

void WeatherService::workerLoop() {
    while (m_running) {
        WeatherSnapshot next;
        bool ok = fetchOnce(next);
        if (ok) {
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                m_snapshot = std::move(next);
            }
            if (m_notifyHwnd) {
                PostMessageW(m_notifyHwnd, WM_WEATHER_UPDATED, 0, 0);
            }
        } else {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_snapshot.isLoading = false;
        }

        // Sleep 20 minutes on success, 60s on failure (checking m_running every 500ms)
        int totalHalfSecs = ok ? (20 * 60 * 2) : (60 * 2);
        for (int i = 0; i < totalHalfSecs && m_running; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
        }
    }
}