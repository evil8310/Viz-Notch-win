#pragma once
#include <windows.h>
#include <atomic>
#include <mutex>
#include <thread>

struct TelemetrySnapshot {
    bool valid = false;
    bool hasGpu = false;
    float cpuPct = 0.0f;    // 0 .. 100
    float ramPct = 0.0f;    // 0 .. 100
    float gpuPct = 0.0f;    // 0 .. 100
    float ramUsedGb = 0.0f;
    float ramTotalGb = 0.0f;
};

class SystemTelemetryMonitor {
public:
    ~SystemTelemetryMonitor();

    void start();
    void stop();
    TelemetrySnapshot getSnapshot() const;

private:
    void workerLoop();

    std::atomic<bool> m_running{ false };
    std::thread m_worker;
    mutable std::mutex m_mutex;
    TelemetrySnapshot m_snapshot;
};