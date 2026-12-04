#pragma once
#include <windows.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <string>

enum class AudioDeviceKind {
    Speaker,
    Headphones,
    Earbuds
};

enum class AudioDeviceEvent {
    None,
    PersonalDeviceConnected,
    PersonalDeviceDisconnected
};

struct AudioStatusSnapshot {
    AudioDeviceKind deviceKind = AudioDeviceKind::Speaker;
    std::wstring deviceName;
    bool isPersonalDevice = false; // True for AirPods, earphones, headphones, headsets

    bool micActive = false;
    std::wstring micAppName;
};

class AudioStatusMonitor {
public:
    bool initialize();
    void shutdown();

    AudioDeviceEvent pollOutputDevice();
    bool pollMicrophone(); // Returns true if micActive or micAppName changed

    const AudioStatusSnapshot& getSnapshot() const { return m_snapshot; }

private:
    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> m_enumerator;
    AudioStatusSnapshot m_snapshot;
    std::wstring m_lastDeviceId;
    bool m_deviceInitialized = false;
};