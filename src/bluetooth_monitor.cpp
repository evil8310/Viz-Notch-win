#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "bluetooth_monitor.hpp"

#include <setupapi.h>
#include <devpropdef.h>
#include <bluetoothapis.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Devices.Radios.h>
#include <winrt/Windows.Devices.Enumeration.h>

#include <algorithm>
#include <cstring>
#include <unordered_map>
#include <vector>

using namespace winrt;
using namespace winrt::Windows::Foundation;
using namespace winrt::Windows::Foundation::Collections;
using namespace winrt::Windows::Devices::Radios;
using namespace winrt::Windows::Devices::Enumeration;

namespace {
    // Bluetooth Classic + Bluetooth LE association endpoints
    constexpr wchar_t kBluetoothAqsFilter[] =
        L"System.Devices.Aep.ProtocolId:=\"{e0cbf06c-cd8b-4647-bb8a-263b43f0f974}\" OR "
        L"System.Devices.Aep.ProtocolId:=\"{bb7bb05e-5972-42b5-94fc-76eaa7084d49}\"";

    // DEVPKEY_Bluetooth_Battery {104EA319-6EE2-4701-BD47-8DDBF425BBE5}, 2
    constexpr DEVPROPKEY kDevPkeyBtBattery = {
        { 0x104EA319, 0x6EE2, 0x4701, { 0xBD, 0x47, 0x8D, 0xDB, 0xF4, 0x25, 0xBB, 0xE5 } }, 2
    };

    // DEVPKEY_Device_ContainerId {8C7ED206-3F8A-4827-B3AB-AE9E1FAEFC6C}, 2
    constexpr DEVPROPKEY kDevPkeyContainerId = {
        { 0x8C7ED206, 0x3F8A, 0x4827, { 0xB3, 0xAB, 0xAE, 0x9E, 0x1F, 0xAE, 0xFC, 0x6C } }, 2
    };

    // DEVPKEY_Device_FriendlyName {A45C254E-DF1C-4EFD-8020-67D146A850E0}, 14
    constexpr DEVPROPKEY kDevPkeyFriendlyName = {
        { 0xA45C254E, 0xDF1C, 0x4EFD, { 0x80, 0x20, 0x67, 0xD1, 0x46, 0xA8, 0x50, 0xE0 } }, 14
    };

    // GUID_DEVCLASS_BLUETOOTH {E0CBF06C-CD8B-4647-BB8A-263B43F0F974}
    constexpr GUID kGuidDevClassBluetooth = {
        0xE0CBF06C, 0xCD8B, 0x4647, { 0xBB, 0x8A, 0x26, 0x3B, 0x43, 0xF0, 0xF9, 0x74 }
    };

    struct TrackedBtDevice {
        std::wstring name;
        bool connected = false;
        bool hasContainerId = false;
        GUID containerId{};
        int batteryPercent = -1;
    };

    struct PnpBatteryEntry {
        bool hasContainerId = false;
        GUID containerId{};
        std::wstring name;
        int batteryPercent = -1;
    };

    bool guidEqual(const GUID& a, const GUID& b) {
        return std::memcmp(&a, &b, sizeof(GUID)) == 0;
    }

    bool isWin32BluetoothRadioOn() {
        BLUETOOTH_FIND_RADIO_PARAMS params = { sizeof(BLUETOOTH_FIND_RADIO_PARAMS) };
        HANDLE hRadio = nullptr;
        HBLUETOOTH_RADIO_FIND hFind = BluetoothFindFirstRadio(&params, &hRadio);
        if (hFind) {
            if (hRadio) CloseHandle(hRadio);
            BluetoothFindRadioClose(hFind);
            return true;
        }
        return false;
    }

    bool hasWin32BluetoothAdapter() {
        HDEVINFO devInfo = SetupDiGetClassDevsW(
            &kGuidDevClassBluetooth, nullptr, nullptr, DIGCF_PRESENT);
        if (devInfo == INVALID_HANDLE_VALUE) return false;

        SP_DEVINFO_DATA devData = {};
        devData.cbSize = sizeof(devData);
        bool found = (SetupDiEnumDeviceInfo(devInfo, 0, &devData) != FALSE);
        SetupDiDestroyDeviceInfoList(devInfo);
        return found;
    }

    std::vector<PnpBatteryEntry> querySystemBluetoothBatteries() {
        std::vector<PnpBatteryEntry> results;
        const wchar_t* enumerators[] = { L"BTHENUM", L"BTHLE", L"BTHLEDEVICE" };

        for (const wchar_t* enumerator : enumerators) {
            HDEVINFO devInfo = SetupDiGetClassDevsW(
                nullptr, enumerator, nullptr, DIGCF_ALLCLASSES | DIGCF_PRESENT);
            if (devInfo == INVALID_HANDLE_VALUE) continue;

            SP_DEVINFO_DATA devData = {};
            devData.cbSize = sizeof(devData);

            for (DWORD i = 0; SetupDiEnumDeviceInfo(devInfo, i, &devData); ++i) {
                DEVPROPTYPE propType = 0;
                BYTE batteryVal = 0;
                DWORD reqSize = 0;

                if (!SetupDiGetDevicePropertyW(devInfo, &devData, &kDevPkeyBtBattery,
                        &propType, &batteryVal, sizeof(batteryVal), &reqSize, 0) ||
                    propType != DEVPROP_TYPE_BYTE || batteryVal > 100) {
                    continue;
                }

                PnpBatteryEntry entry;
                entry.batteryPercent = static_cast<int>(batteryVal);

                GUID cid{};
                if (SetupDiGetDevicePropertyW(devInfo, &devData, &kDevPkeyContainerId,
                        &propType, reinterpret_cast<PBYTE>(&cid), sizeof(cid), &reqSize, 0) &&
                    propType == DEVPROP_TYPE_GUID) {
                    entry.hasContainerId = true;
                    entry.containerId = cid;
                }

                wchar_t nameBuf[256] = {};
                if (SetupDiGetDevicePropertyW(devInfo, &devData, &kDevPkeyFriendlyName,
                        &propType, reinterpret_cast<PBYTE>(nameBuf), sizeof(nameBuf), &reqSize, 0) &&
                    propType == DEVPROP_TYPE_STRING) {
                    entry.name = nameBuf;
                }

                results.push_back(std::move(entry));
            }

            SetupDiDestroyDeviceInfoList(devInfo);
        }

        return results;
    }

    int findBatteryForDevice(const TrackedBtDevice& dev, const std::vector<PnpBatteryEntry>& entries) {
        if (dev.hasContainerId) {
            for (const auto& e : entries) {
                if (e.hasContainerId && guidEqual(e.containerId, dev.containerId)) {
                    return e.batteryPercent;
                }
            }
        }
        if (!dev.name.empty()) {
            for (const auto& e : entries) {
                if (!e.name.empty() && e.name.find(dev.name) != std::wstring::npos) {
                    return e.batteryPercent;
                }
            }
        }
        return -1;
    }
}

BluetoothMonitor::~BluetoothMonitor() {
    stop();
}

void BluetoothMonitor::start(HWND targetHwnd) {
    if (m_running.exchange(true)) return;
    m_hwnd = targetHwnd;
    m_stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    m_refreshEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    m_worker = std::thread(&BluetoothMonitor::workerLoop, this);
}

void BluetoothMonitor::stop() {
    if (!m_running.exchange(false)) return;
    if (m_stopEvent) SetEvent(m_stopEvent);
    if (m_worker.joinable()) m_worker.join();
    if (m_stopEvent) {
        CloseHandle(m_stopEvent);
        m_stopEvent = nullptr;
    }
    if (m_refreshEvent) {
        CloseHandle(m_refreshEvent);
        m_refreshEvent = nullptr;
    }
}

BluetoothSnapshot BluetoothMonitor::getSnapshot() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_snapshot;
}

void BluetoothMonitor::workerLoop() {
    init_apartment(apartment_type::multi_threaded);

    try {
        Radio btRadio{ nullptr };
        event_token radioToken{};

        auto publishRadioState = [this](bool isOn, bool isInitial) {
            bool changed = false;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                if (!m_snapshot.radioAvailable || m_snapshot.radioOn != isOn) {
                    bool wasAvailable = m_snapshot.radioAvailable;
                    m_snapshot.radioAvailable = true;
                    m_snapshot.radioOn = isOn;
                    if (!isInitial && wasAvailable) {
                        m_snapshot.lastEvent = isOn ? BtEventKind::RadioOn : BtEventKind::RadioOff;
                        m_snapshot.lastDeviceName = L"Bluetooth";
                        m_snapshot.lastEventBattery = -1;
                        m_snapshot.eventSeq++;
                    }
                    changed = true;
                }
            }
            if (changed) {
                if (m_refreshEvent) SetEvent(m_refreshEvent);
                if (m_hwnd) PostMessageW(m_hwnd, WM_BT_UPDATED, 0, 0);
            }
        };

        auto acquireBluetoothRadio = [&]() {
            if (btRadio) return;
            try {
                auto radios = Radio::GetRadiosAsync().get();
                for (auto const& r : radios) {
                    if (r.Kind() == RadioKind::Bluetooth) {
                        btRadio = r;
                        break;
                    }
                }
            } catch (...) {
                btRadio = nullptr;
            }

            if (btRadio) {
                publishRadioState(btRadio.State() == RadioState::On, true);
                try {
                    radioToken = btRadio.StateChanged([publishRadioState](Radio const& sender, IInspectable const&) {
                        publishRadioState(sender.State() == RadioState::On, false);
                    });
                } catch (...) {}
            }
        };

        acquireBluetoothRadio();

        bool win32AdapterSeen = false;
        auto pollWin32RadioFallback = [&](bool isInitial) {
            bool on = isWin32BluetoothRadioOn();
            if (on) {
                win32AdapterSeen = true;
                publishRadioState(true, isInitial);
            } else if (win32AdapterSeen || hasWin32BluetoothAdapter()) {
                win32AdapterSeen = true;
                publishRadioState(false, isInitial);
            }
        };

        if (!btRadio) {
            pollWin32RadioFallback(true);
        }

        std::mutex devMutex;
        std::unordered_map<std::wstring, TrackedBtDevice> devices;
        std::atomic<bool> enumCompleted{ false };
        std::atomic<int> fastPollsRemaining{ 0 };

        auto extractContainerId = [](IMapView<hstring, IInspectable> const& props, GUID& outGuid) -> bool {
            if (auto val = props.TryLookup(L"System.Devices.ContainerId")) {
                try {
                    winrt::guid g = unbox_value<winrt::guid>(val);
                    std::memcpy(&outGuid, &g, sizeof(GUID));
                    return true;
                } catch (...) {}
            }
            return false;
        };

        auto props = single_threaded_vector<hstring>({
            L"System.Devices.Aep.IsConnected",
            L"System.Devices.ContainerId"
        });
        DeviceWatcher watcher = DeviceInformation::CreateWatcher(
            kBluetoothAqsFilter, props, DeviceInformationKind::AssociationEndpoint);

        auto addedToken = watcher.Added([&](DeviceWatcher const&, DeviceInformation const& info) {
            std::wstring id(info.Id().c_str());
            std::wstring name(info.Name().c_str());
            bool conn = false;
            if (auto val = info.Properties().TryLookup(L"System.Devices.Aep.IsConnected")) {
                conn = unbox_value_or<bool>(val, false);
            }

            TrackedBtDevice tracked;
            tracked.name = name;
            tracked.connected = conn;
            tracked.hasContainerId = extractContainerId(info.Properties(), tracked.containerId);

            bool notify = false;
            {
                std::lock_guard<std::mutex> lk(devMutex);
                devices[id] = tracked;
                if (enumCompleted.load(std::memory_order_relaxed) && conn && !name.empty()) {
                    notify = true;
                }
            }

            if (notify) {
                int pct = findBatteryForDevice(tracked, querySystemBluetoothBatteries());
                {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    m_snapshot.lastEvent = BtEventKind::DeviceConnected;
                    m_snapshot.lastDeviceName = name;
                    m_snapshot.lastEventBattery = pct;
                    m_snapshot.eventSeq++;
                }
                fastPollsRemaining.store(3, std::memory_order_relaxed);
                if (m_refreshEvent) SetEvent(m_refreshEvent);
                if (m_hwnd) PostMessageW(m_hwnd, WM_BT_UPDATED, 0, 0);
            }
        });

        auto updatedToken = watcher.Updated([&](DeviceWatcher const&, DeviceInformationUpdate const& upd) {
            auto val = upd.Properties().TryLookup(L"System.Devices.Aep.IsConnected");
            if (!val) return;
            bool nowConn = unbox_value_or<bool>(val, false);

            std::wstring id(upd.Id().c_str());
            TrackedBtDevice copy;
            bool transitioned = false;

            {
                std::lock_guard<std::mutex> lk(devMutex);
                auto it = devices.find(id);
                if (it != devices.end() && it->second.connected != nowConn) {
                    it->second.connected = nowConn;
                    if (!nowConn) it->second.batteryPercent = -1;
                    copy = it->second;
                    if (enumCompleted.load(std::memory_order_relaxed) && !copy.name.empty()) {
                        transitioned = true;
                    }
                }
            }

            if (transitioned) {
                int pct = nowConn ? findBatteryForDevice(copy, querySystemBluetoothBatteries()) : -1;
                {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    m_snapshot.lastEvent = nowConn ? BtEventKind::DeviceConnected : BtEventKind::DeviceDisconnected;
                    m_snapshot.lastDeviceName = copy.name;
                    m_snapshot.lastEventBattery = pct;
                    m_snapshot.eventSeq++;
                }
                if (nowConn) fastPollsRemaining.store(3, std::memory_order_relaxed);
                if (m_refreshEvent) SetEvent(m_refreshEvent);
                if (m_hwnd) PostMessageW(m_hwnd, WM_BT_UPDATED, 0, 0);
            }
        });

        auto removedToken = watcher.Removed([&](DeviceWatcher const&, DeviceInformationUpdate const& upd) {
            std::lock_guard<std::mutex> lk(devMutex);
            devices.erase(std::wstring(upd.Id().c_str()));
            if (m_refreshEvent) SetEvent(m_refreshEvent);
        });

        auto enumDoneToken = watcher.EnumerationCompleted([&](DeviceWatcher const&, IInspectable const&) {
            enumCompleted.store(true, std::memory_order_relaxed);
            if (m_refreshEvent) SetEvent(m_refreshEvent);
        });

        watcher.Start();

        auto refreshBatteries = [&]() {
            bool anyConnected = false;
            {
                std::lock_guard<std::mutex> lk(devMutex);
                for (const auto& kv : devices) {
                    if (kv.second.connected) { anyConnected = true; break; }
                }
            }

            std::vector<PnpBatteryEntry> pnpEntries;
            if (anyConnected) {
                pnpEntries = querySystemBluetoothBatteries();
            }

            std::vector<BtDeviceBattery> activeList;
            std::wstring primaryName;
            int primaryPct = -1;

            {
                std::lock_guard<std::mutex> lk(devMutex);
                for (auto& kv : devices) {
                    if (!kv.second.connected || kv.second.name.empty()) continue;
                    int pct = findBatteryForDevice(kv.second, pnpEntries);
                    kv.second.batteryPercent = pct;
                    activeList.push_back({ kv.second.name, pct });
                    if (pct >= 0 && primaryPct < 0) {
                        primaryName = kv.second.name;
                        primaryPct = pct;
                    }
                }
            }

            bool changed = false;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                if (m_snapshot.primaryBatteryDevice != primaryName ||
                    m_snapshot.primaryBatteryPercent != primaryPct ||
                    m_snapshot.connectedDevices.size() != activeList.size()) {
                    m_snapshot.primaryBatteryDevice = std::move(primaryName);
                    m_snapshot.primaryBatteryPercent = primaryPct;
                    m_snapshot.connectedDevices = std::move(activeList);
                    changed = true;
                }
            }

            if (changed && m_hwnd) {
                PostMessageW(m_hwnd, WM_BT_UPDATED, 0, 0);
            }
        };

        HANDLE waitHandles[2] = { m_stopEvent, m_refreshEvent };
        int radioPollTick = 0;

        while (m_running) {
            DWORD waitRes = WaitForMultipleObjects(2, waitHandles, FALSE, 1000);
            if (waitRes == WAIT_OBJECT_0) break; // stopEvent signaled

            if (btRadio) {
                try {
                    publishRadioState(btRadio.State() == RadioState::On, false);
                } catch (...) {
                    btRadio = nullptr;
                    pollWin32RadioFallback(false);
                }
            } else {
                pollWin32RadioFallback(false);
            }

            bool signaledRefresh = (waitRes == WAIT_OBJECT_0 + 1);
            int fast = fastPollsRemaining.load(std::memory_order_relaxed);
            if (signaledRefresh || fast > 0 || ++radioPollTick >= 8) {
                radioPollTick = 0;
                if (fast > 0) {
                    fastPollsRemaining.store(fast - 1, std::memory_order_relaxed);
                }
                refreshBatteries();
            }
        }

        watcher.Added(addedToken);
        watcher.Updated(updatedToken);
        watcher.Removed(removedToken);
        watcher.EnumerationCompleted(enumDoneToken);
        if (watcher.Status() == DeviceWatcherStatus::Started ||
            watcher.Status() == DeviceWatcherStatus::EnumerationCompleted) {
            watcher.Stop();
        }
        if (btRadio && radioToken) {
            btRadio.StateChanged(radioToken);
        }
    } catch (...) {
        // Ignore gracefully if Bluetooth stack is unavailable
    }

    uninit_apartment();
}