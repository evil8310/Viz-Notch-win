#include "battery.hpp"
#include <algorithm>

BatteryEvent BatteryMonitor::poll() {
    SYSTEM_POWER_STATUS sps = {};
    if (!GetSystemPowerStatus(&sps)) {
        return BatteryEvent::None;
    }

    BatterySnapshot next;
    // BatteryFlag bit 128 = No system battery; 255 = Unknown status
    bool noBattery = (sps.BatteryFlag == 255) || ((sps.BatteryFlag & 128) != 0) || (sps.BatteryLifePercent == 255);
    next.hasBattery = !noBattery;

    if (next.hasBattery) {
        next.percent = std::clamp<int>(static_cast<int>(sps.BatteryLifePercent), 0, 100);
        next.isPluggedIn = (sps.ACLineStatus == 1);
        next.isCharging = ((sps.BatteryFlag & 8) != 0) || (next.isPluggedIn && next.percent < 100);
        next.isBatterySaver = (sps.SystemStatusFlag == 1);
        next.isLow = (!next.isPluggedIn && next.percent <= 20);
        next.isCritical = (!next.isPluggedIn && next.percent <= 10);
    }

    if (!m_initialized) {
        m_snapshot = next;
        m_initialized = true;
        return BatteryEvent::None;
    }

    BatteryEvent ev = BatteryEvent::None;
    if (next.hasBattery && m_snapshot.hasBattery) {
        if (next.isPluggedIn != m_snapshot.isPluggedIn) {
            ev = next.isPluggedIn ? BatteryEvent::PluggedIn : BatteryEvent::Unplugged;
        } else if (!next.isPluggedIn) {
            if (m_snapshot.percent > 10 && next.percent <= 10) {
                ev = BatteryEvent::CriticalBattery;
            } else if (m_snapshot.percent > 20 && next.percent <= 20) {
                ev = BatteryEvent::LowBattery;
            }
        }
    }

    m_snapshot = next;
    return ev;
}