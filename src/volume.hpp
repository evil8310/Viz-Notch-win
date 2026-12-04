#pragma once
#include <windows.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <wrl/client.h>
#include <mutex>

constexpr UINT WM_VOLUME_UPDATED       = WM_APP + 3;
constexpr UINT WM_AUDIO_DEVICE_CHANGED = WM_APP + 4;

struct VolumeSnapshot {
    float level = 0.0f; // 0.0f to 1.0f
    bool muted = false;
    bool valid = false;
};

class VolumeMonitor {
public:
    ~VolumeMonitor();

    bool initialize(HWND notifyHwnd);
    void shutdown();
    void rebindDefaultDevice();

    VolumeSnapshot getSnapshot() const;
    void adjustVolume(float delta);
    void toggleMute();

private:
    class EndpointCallback;
    class DeviceCallback;

    void onVolumeEvent(float level, bool muted);
    void onDeviceChanged();

    HWND m_notifyHwnd = nullptr;
    mutable std::mutex m_mutex;
    VolumeSnapshot m_snapshot;

    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> m_enumerator;
    Microsoft::WRL::ComPtr<IAudioEndpointVolume> m_endpointVolume;
    Microsoft::WRL::ComPtr<IAudioEndpointVolumeCallback> m_volCallback;
    Microsoft::WRL::ComPtr<IMMNotificationClient> m_devCallback;
};