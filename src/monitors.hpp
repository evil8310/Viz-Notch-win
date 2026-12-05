#pragma once
#include <windows.h>
#include <string>
#include <vector>

struct MonitorEntry {
    HMONITOR handle = nullptr;
    RECT rect{};
    bool isPrimary = false;
    std::wstring label;
};

std::vector<MonitorEntry> enumerateMonitors();