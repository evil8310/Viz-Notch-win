#pragma once
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

constexpr UINT WM_BT_UPDATED = WM_APP + 8;

enum class BtEventKind {
    None,
    RadioOn,
    RadioOff,
    DeviceConnected,
    DeviceDisconnected
};

struct BtDeviceBattery {
    std::wstring name;
    int batteryPercent = -1; // 0..100, or -1 if device does not report battery
};

struct BluetoothSnapshot {
    bool radioAvailable = false;
    bool radioOn = false;

    BtEventKind lastEvent = BtEventKind::None;
    std::wstring lastDeviceName;
    int lastEventBattery = -1;
    uint64_t eventSeq = 0; // Increments only on real-time state/device transitions

    // Primary connected device with a known battery level (for notch badge/pill)
    std::wstring primaryBatteryDevice;
    int primaryBatteryPercent = -1;
    std::vector<BtDeviceBattery> connectedDevices;
};

class BluetoothMonitor {
public:
    ~BluetoothMonitor();

    void start(HWND targetHwnd);
    void stop();
    BluetoothSnapshot getSnapshot() const;

private:
    void workerLoop();

    HWND m_hwnd = nullptr;
    HANDLE m_stopEvent = nullptr;
    HANDLE m_refreshEvent = nullptr;
    std::atomic<bool> m_running{ false };
    std::thread m_worker;

    mutable std::mutex m_mutex;
    BluetoothSnapshot m_snapshot;
};