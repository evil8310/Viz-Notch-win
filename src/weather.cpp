#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "weather.hpp"
#include <winhttp.h>
#include <locationapi.h>
#include <shlobj.h>
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

using Microsoft::WRL::ComPtr;

namespace {
    std::wstring utf8ToWide(const std::string& s) {
        if (s.empty()) return L"";
        int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
        if (len <= 0) return L"";
        std::wstring out(static_cast<size_t>(len), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), len);
        return out;
    }

    std::string wideToUtf8(const std::wstring& s) {
        if (s.empty()) return "";
        int len = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
        if (len <= 0) return "";
        std::string out(static_cast<size_t>(len), '\0');
        WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), len, nullptr, nullptr);
        return out;
    }

    std::wstring urlEncodeWide(const std::wstring& input) {
        std::string utf8 = wideToUtf8(input);
        std::wstring encoded;
        wchar_t hex[4] = {};
        for (unsigned char c : utf8) {
            if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
                encoded.push_back(static_cast<wchar_t>(c));
            } else {
                std::swprintf(hex, ARRAYSIZE(hex), L"%%%02X", c);
                encoded += hex;
            }
        }
        return encoded;
    }

    std::wstring settingsIniPath() {
        wchar_t appData[MAX_PATH] = {};
        if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, appData))) {
            return std::wstring(appData) + L"\\Viz-Notch\\settings.ini";
        }
        return L"settings.ini";
    }

    bool httpGetHttps(const wchar_t* host, const wchar_t* path, std::string& outBody) {
        outBody.clear();
        HINTERNET hSession = WinHttpOpen(
            L"Viz-Notch/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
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
        ++pos;
        while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\r' || json[pos] == '\n')) {
            ++pos;
        }
        if (pos >= json.size() || json[pos] != '"') return false;
        ++pos;

        std::string raw;
        while (pos < json.size()) {
            if (json[pos] == '\\' && pos + 1 < json.size()) {
                char nxt = json[++pos];
                if (nxt == '"' || nxt == '\\' || nxt == '/') raw.push_back(nxt);
                ++pos;
                continue;
            }
            if (json[pos] == '"') {
                outVal = std::move(raw);
                return true;
            }
            raw.push_back(json[pos++]);
        }
        return false;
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

    std::wstring reverseGeocodeCity(double lat, double lon) {
        wchar_t path[256] = {};
        std::swprintf(
            path, ARRAYSIZE(path),
            L"/data/reverse-geocode-client?latitude=%.4f&longitude=%.4f&localityLanguage=en",
            lat, lon);

        std::string body;
        if (httpGetHttps(L"api.bigdatacloud.net", path, body)) {
            std::string name;
            if (extractJsonString(body, "city", name) && !name.empty()) {
                return utf8ToWide(name);
            }
            if (extractJsonString(body, "locality", name) && !name.empty()) {
                return utf8ToWide(name);
            }
            if (extractJsonString(body, "principalSubdivision", name) && !name.empty()) {
                return utf8ToWide(name);
            }
        }
        return L"Local";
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

void WeatherService::clearLocationCache() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_cachedLoc = CachedLocation{};
}

void WeatherService::setManualCity(const std::wstring& city) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_manualCity = city;
    m_cachedLoc = CachedLocation{};
}

WeatherSnapshot WeatherService::getSnapshot() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_snapshot;
}

bool WeatherService::tryManualOverride(CachedLocation& outLoc) {
    std::wstring city;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        city = m_manualCity;
    }

    // Fallback to INI only if no in-memory city was set (keeps manual Lat/Lon support)
    if (city.empty()) {
        std::wstring ini = settingsIniPath();
        wchar_t latBuf[64] = {}, lonBuf[64] = {}, cityBuf[128] = {};
        GetPrivateProfileStringW(L"Weather", L"Latitude",  L"", latBuf,  ARRAYSIZE(latBuf),  ini.c_str());
        GetPrivateProfileStringW(L"Weather", L"Longitude", L"", lonBuf,  ARRAYSIZE(lonBuf),  ini.c_str());
        GetPrivateProfileStringW(L"Weather", L"City",      L"", cityBuf, ARRAYSIZE(cityBuf), ini.c_str());

        if (latBuf[0] != L'\0' && lonBuf[0] != L'\0') {
            wchar_t* endLat = nullptr;
            wchar_t* endLon = nullptr;
            double lat = std::wcstod(latBuf, &endLat);
            double lon = std::wcstod(lonBuf, &endLon);
            if (endLat != latBuf && endLon != lonBuf &&
                std::isfinite(lat) && std::isfinite(lon) &&
                lat >= -90.0 && lat <= 90.0 && lon >= -180.0 && lon <= 180.0) {
                outLoc.valid = true;
                outLoc.lat = lat;
                outLoc.lon = lon;
                outLoc.city = (cityBuf[0] != L'\0') ? std::wstring(cityBuf) : reverseGeocodeCity(lat, lon);
                return true;
            }
        }
        city = cityBuf;
    }

    if (city.empty()) return false;

    auto geocodeCity = [&](const std::wstring& query) -> bool {
        if (query.empty()) return false;
        std::wstring path = L"/v1/search?name=" + urlEncodeWide(query) + L"&count=1&language=en&format=json";
        std::string body;
        if (!httpGetHttps(L"geocoding-api.open-meteo.com", path.c_str(), body)) return false;

        size_t resPos = body.find("\"results\"");
        if (resPos == std::string::npos) return false;

        double lat = 0.0, lon = 0.0;
        if (!extractJsonNumber(body, "latitude", lat, resPos) ||
            !extractJsonNumber(body, "longitude", lon, resPos)) {
            return false;
        }

        std::string resolvedName;
        extractJsonString(body, "name", resolvedName, resPos);
        outLoc.valid = true;
        outLoc.lat = lat;
        outLoc.lon = lon;
        outLoc.city = !resolvedName.empty() ? utf8ToWide(resolvedName) : query;
        return true;
    };

    if (geocodeCity(city)) return true;

    // Open-Meteo rejects "City, Country" strings — retry with just the city part before the comma
    size_t comma = city.find(L',');
    if (comma != std::wstring::npos) {
        std::wstring shortCity = city.substr(0, comma);
        while (!shortCity.empty() && shortCity.back() == L' ') shortCity.pop_back();
        if (geocodeCity(shortCity)) return true;
    }

    return false;
}

bool WeatherService::tryWindowsLocation(CachedLocation& outLoc) {
    ComPtr<ILocation> location;
    if (FAILED(CoCreateInstance(__uuidof(Location), nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&location))) || !location) {
        return false;
    }

    IID reportTypes[] = { __uuidof(ILatLongReport) };
    location->RequestPermissions(nullptr, reportTypes, 1, FALSE);

    LOCATION_REPORT_STATUS status = REPORT_NOT_SUPPORTED;
    for (int i = 0; i < 15 && m_running; ++i) {
        if (FAILED(location->GetReportStatus(__uuidof(ILatLongReport), &status))) {
            return false;
        }
        if (status == REPORT_RUNNING) break;
        if (status == REPORT_ACCESS_DENIED || status == REPORT_NOT_SUPPORTED || status == REPORT_ERROR) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }

    if (status != REPORT_RUNNING) return false;

    ComPtr<ILocationReport> report;
    if (FAILED(location->GetReport(__uuidof(ILatLongReport), &report)) || !report) {
        return false;
    }

    ComPtr<ILatLongReport> llReport;
    if (FAILED(report.As(&llReport)) || !llReport) {
        return false;
    }

    DOUBLE lat = 0.0, lon = 0.0;
    if (FAILED(llReport->GetLatitude(&lat)) || FAILED(llReport->GetLongitude(&lon))) {
        return false;
    }
    if (!std::isfinite(lat) || !std::isfinite(lon) || (lat == 0.0 && lon == 0.0)) {
        return false;
    }

    outLoc.valid = true;
    outLoc.lat = lat;
    outLoc.lon = lon;
    outLoc.city = reverseGeocodeCity(lat, lon);
    return true;
}

bool WeatherService::tryIpGeolocation(CachedLocation& outLoc) {
    std::string geoBody;
    if (!httpGetHttps(L"get.geojs.io", L"/v1/ip/geo.json", geoBody)) {
        return false;
    }

    double parsedLat = 0.0, parsedLon = 0.0;
    if (!extractJsonNumber(geoBody, "latitude", parsedLat) ||
        !extractJsonNumber(geoBody, "longitude", parsedLon)) {
        return false;
    }

    std::string parsedCity;
    extractJsonString(geoBody, "city", parsedCity);

    outLoc.valid = true;
    outLoc.lat = parsedLat;
    outLoc.lon = parsedLon;
    outLoc.city = !parsedCity.empty() ? utf8ToWide(parsedCity) : L"Local";
    return true;
}

bool WeatherService::resolveLocation(CachedLocation& outLoc) {
    // Reuse cached location across 20-minute refreshes so IP routing changes never cause jumping
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_cachedLoc.valid) {
            outLoc = m_cachedLoc;
            return true;
        }
    }

    CachedLocation resolved;
    if (!tryManualOverride(resolved) &&
        !tryWindowsLocation(resolved) &&
        !tryIpGeolocation(resolved)) {
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_cachedLoc = resolved;
    }
    outLoc = std::move(resolved);
    return true;
}

bool WeatherService::fetchOnce(WeatherSnapshot& out) {
    CachedLocation loc;
    if (!resolveLocation(loc)) {
        return false;
    }

    // Fetch current + hourly forecast from Open-Meteo (HTTPS, no key)
    wchar_t path[256] = {};
    std::swprintf(
        path, ARRAYSIZE(path),
        L"/v1/forecast?latitude=%.4f&longitude=%.4f&current=temperature_2m,weather_code,is_day&hourly=temperature_2m,weather_code&forecast_days=2&timezone=auto",
        loc.lat, loc.lon);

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
    out.city = loc.city;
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
    HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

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

    if (SUCCEEDED(hrCom)) {
        CoUninitialize();
    }
}