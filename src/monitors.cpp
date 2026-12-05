#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "monitors.hpp"
#include <algorithm>
#include <cstdio>

namespace {
    BOOL CALLBACK monitorEnumProc(HMONITOR hMon, HDC, LPRECT, LPARAM lParam) {
        auto* list = reinterpret_cast<std::vector<MonitorEntry>*>(lParam);
        MONITORINFOEXW mi = {};
        mi.cbSize = sizeof(mi);
        if (!GetMonitorInfoW(hMon, &mi)) return TRUE;

        MonitorEntry entry;
        entry.handle = hMon;
        entry.rect = mi.rcMonitor;
        entry.isPrimary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
        list->push_back(std::move(entry));
        return TRUE;
    }
}

std::vector<MonitorEntry> enumerateMonitors() {
    std::vector<MonitorEntry> list;
    EnumDisplayMonitors(nullptr, nullptr, monitorEnumProc, reinterpret_cast<LPARAM>(&list));

    // Primary display first, then left-to-right
    std::sort(list.begin(), list.end(), [](const MonitorEntry& a, const MonitorEntry& b) {
        if (a.isPrimary != b.isPrimary) return a.isPrimary > b.isPrimary;
        if (a.rect.left != b.rect.left) return a.rect.left < b.rect.left;
        return a.rect.top < b.rect.top;
    });

    for (size_t i = 0; i < list.size(); ++i) {
        int w = list[i].rect.right - list[i].rect.left;
        int h = list[i].rect.bottom - list[i].rect.top;
        wchar_t buf[96] = {};
        std::swprintf(buf, ARRAYSIZE(buf), L"Display %zu (%dx%d)%s",
                      i + 1, w, h, list[i].isPrimary ? L" \x2022 Primary" : L"");
        list[i].label = buf;
    }

    return list;
}