#pragma once
#include <windows.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <string>
#include <vector>

struct AppAudioSession {
    std::wstring appName;
    float volume = 1.0f;   // 0.0f..1.0f
    bool muted = false;
    bool isActive = false;
};

class AppMixer {
public:
    bool initialize();
    void shutdown();

    void refresh();
    void setAppVolume(const std::wstring& appName, float level);
    void toggleAppMute(const std::wstring& appName);

    const std::vector<AppAudioSession>& getSessions() const { return m_sessions; }

private:
    Microsoft::WRL::ComPtr<IMMDeviceEnumerator> m_enumerator;
    std::vector<AppAudioSession> m_sessions;
};