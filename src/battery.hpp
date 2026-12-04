#pragma once
#include <windows.h>

enum class BatteryEvent {
    None,
    PluggedIn,
    Unplugged,
    LowBattery,
    CriticalBattery
};

struct BatterySnapshot {
    bool hasBattery = false;
    int percent = 100;
    bool isPluggedIn = false;
    bool isCharging = false;
    bool isBatterySaver = false;
    bool isLow = false;
    bool isCritical = false;
};

class BatteryMonitor {
public:
    BatteryEvent poll();
    const BatterySnapshot& getSnapshot() const { return m_snapshot; }

private:
    bool m_initialized = false;
    BatterySnapshot m_snapshot;
};