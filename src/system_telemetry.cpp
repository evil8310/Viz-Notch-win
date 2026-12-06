#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "system_telemetry.hpp"
#include <pdh.h>
#include <pdhmsg.h>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <vector>

namespace {
    uint64_t fileTimeToU64(const FILETIME& ft) {
        return (static_cast<uint64_t>(ft.dwHighDateTime) << 32) |
               static_cast<uint64_t>(ft.dwLowDateTime);
    }
}

SystemTelemetryMonitor::~SystemTelemetryMonitor() {
    stop();
}

void SystemTelemetryMonitor::start() {
    if (m_running.exchange(true)) return;
    m_worker = std::thread(&SystemTelemetryMonitor::workerLoop, this);
}

void SystemTelemetryMonitor::stop() {
    if (!m_running.exchange(false)) return;
    if (m_worker.joinable()) {
        m_worker.join();
    }
}

TelemetrySnapshot SystemTelemetryMonitor::getSnapshot() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_snapshot;
}

void SystemTelemetryMonitor::workerLoop() {
    // Initialize PDH wildcard query for GPU Engine utilization
    PDH_HQUERY gpuQuery = nullptr;
    PDH_HCOUNTER gpuCounter = nullptr;
    bool gpuReady = false;

    if (PdhOpenQueryW(nullptr, 0, &gpuQuery) == ERROR_SUCCESS) {
        if (PdhAddEnglishCounterW(gpuQuery, L"\\GPU Engine(*)\\Utilization Percentage", 0, &gpuCounter) == ERROR_SUCCESS) {
            PdhCollectQueryData(gpuQuery);
            gpuReady = true;
        }
    }

    FILETIME prevIdle{}, prevKernel{}, prevUser{};
    bool hasPrevCpu = (GetSystemTimes(&prevIdle, &prevKernel, &prevUser) != 0);

    while (m_running.load()) {
        // Sleep in small slices so stop() exits promptly
        for (int i = 0; i < 10 && m_running.load(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        if (!m_running.load()) break;

        TelemetrySnapshot snap;
        snap.valid = true;

        // 1. CPU Utilization via GetSystemTimes (kernel time includes idle time)
        FILETIME curIdle{}, curKernel{}, curUser{};
        if (GetSystemTimes(&curIdle, &curKernel, &curUser)) {
            if (hasPrevCpu) {
                uint64_t idleDelta   = fileTimeToU64(curIdle)   - fileTimeToU64(prevIdle);
                uint64_t kernelDelta = fileTimeToU64(curKernel) - fileTimeToU64(prevKernel);
                uint64_t userDelta   = fileTimeToU64(curUser)   - fileTimeToU64(prevUser);
                uint64_t totalDelta  = kernelDelta + userDelta;
                if (totalDelta > 0) {
                    uint64_t busyDelta = (totalDelta > idleDelta) ? (totalDelta - idleDelta) : 0;
                    snap.cpuPct = std::clamp(
                        static_cast<float>(static_cast<double>(busyDelta) * 100.0 / static_cast<double>(totalDelta)),
                        0.0f, 100.0f);
                }
            }
            prevIdle = curIdle;
            prevKernel = curKernel;
            prevUser = curUser;
            hasPrevCpu = true;
        }

        // 2. RAM Utilization via GlobalMemoryStatusEx
        MEMORYSTATUSEX ms{};
        ms.dwLength = sizeof(ms);
        if (GlobalMemoryStatusEx(&ms)) {
            constexpr double kGbDiv = 1024.0 * 1024.0 * 1024.0;
            snap.ramPct     = std::clamp(static_cast<float>(ms.dwMemoryLoad), 0.0f, 100.0f);
            snap.ramTotalGb = static_cast<float>(static_cast<double>(ms.ullTotalPhys) / kGbDiv);
            snap.ramUsedGb  = static_cast<float>(static_cast<double>(ms.ullTotalPhys - ms.ullAvailPhys) / kGbDiv);
        }

        // 3. GPU Utilization via PDH counter array
        if (gpuReady && PdhCollectQueryData(gpuQuery) == ERROR_SUCCESS) {
            DWORD bufSize = 0;
            DWORD itemCount = 0;
            PDH_STATUS st = PdhGetFormattedCounterArrayW(
                gpuCounter, PDH_FMT_DOUBLE, &bufSize, &itemCount, nullptr);
            if (st == PDH_MORE_DATA && bufSize > 0) {
                std::vector<uint8_t> buf(bufSize);
                auto* items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W*>(buf.data());
                if (PdhGetFormattedCounterArrayW(
                        gpuCounter, PDH_FMT_DOUBLE, &bufSize, &itemCount, items) == ERROR_SUCCESS) {
                    double totalGpu = 0.0;
                    for (DWORD i = 0; i < itemCount; ++i) {
                        if (items[i].FmtValue.CStatus == PDH_CSTATUS_VALID_DATA ||
                            items[i].FmtValue.CStatus == PDH_CSTATUS_NEW_DATA) {
                            totalGpu += std::max(0.0, items[i].FmtValue.doubleValue);
                        }
                    }
                    snap.hasGpu = true;
                    snap.gpuPct = std::clamp(static_cast<float>(totalGpu), 0.0f, 100.0f);
                }
            }
        }

        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_snapshot = snap;
        }
    }

    if (gpuQuery) {
        PdhCloseQuery(gpuQuery);
    }
}