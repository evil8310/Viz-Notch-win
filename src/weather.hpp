#pragma once
#include <windows.h>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

constexpr UINT WM_WEATHER_UPDATED = WM_APP + 5;

struct HourlyWeatherPoint {
    std::wstring hourLabel; // e.g., L"7 AM"
    float tempC = 0.0f;
    int weatherCode = 0;    // WMO weather code
};

struct WeatherSnapshot {
    bool valid = false;
    bool isLoading = true;
    std::wstring city;
    float currentTempC = 0.0f;
    int currentCode = 0;
    bool isDay = true;
    std::wstring conditionText;
    std::vector<HourlyWeatherPoint> nextHours; // Up to 6 hours
};

class WeatherService {
public:
    ~WeatherService();

    void start(HWND notifyHwnd);
    void stop();
    void clearLocationCache();
    void setManualCity(const std::wstring& city);
    WeatherSnapshot getSnapshot() const;

private:
    struct CachedLocation {
        bool valid = false;
        double lat = 0.0;
        double lon = 0.0;
        std::wstring city;
    };

    void workerLoop();
    bool resolveLocation(CachedLocation& outLoc);
    bool tryManualOverride(CachedLocation& outLoc);
    bool tryWindowsLocation(CachedLocation& outLoc);
    bool tryIpGeolocation(CachedLocation& outLoc);
    bool fetchOnce(WeatherSnapshot& out);

    HWND m_notifyHwnd = nullptr;
    std::atomic<bool> m_running{ false };
    std::thread m_worker;
    mutable std::mutex m_mutex;
    WeatherSnapshot m_snapshot;
    CachedLocation m_cachedLoc;
    std::wstring m_manualCity;
};