#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "app_mixer.hpp"
#include <audiopolicy.h>
#include <algorithm>
#include <cwctype>
#include <map>

namespace {
    std::wstring resolveProcessName(DWORD pid) {
        if (pid == 0) return L"System Sounds";
        HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!hProc) return L"";

        wchar_t path[MAX_PATH] = {};
        DWORD size = ARRAYSIZE(path);
        std::wstring name;
        if (QueryFullProcessImageNameW(hProc, 0, path, &size)) {
            name = path;
            if (auto slash = name.find_last_of(L"\\/"); slash != std::wstring::npos) {
                name = name.substr(slash + 1);
            }
            if (name.size() > 4 && _wcsicmp(name.c_str() + name.size() - 4, L".exe") == 0) {
                name.resize(name.size() - 4);
            }
            if (!name.empty()) {
                name[0] = static_cast<wchar_t>(std::towupper(name[0]));
            }
        }
        CloseHandle(hProc);

        // Friendly polish for common process names
        if (_wcsicmp(name.c_str(), L"msedge") == 0) return L"Edge";
        if (_wcsicmp(name.c_str(), L"firefox") == 0) return L"Firefox";
        if (_wcsicmp(name.c_str(), L"chrome") == 0) return L"Chrome";
        if (_wcsicmp(name.c_str(), L"brave") == 0) return L"Brave";
        if (_wcsicmp(name.c_str(), L"discord") == 0) return L"Discord";
        if (_wcsicmp(name.c_str(), L"spotify") == 0) return L"Spotify";
        if (_wcsicmp(name.c_str(), L"vlc") == 0) return L"VLC";
        return name;
    }

    template <typename Fn>
    void forEachRenderSession(IMMDeviceEnumerator* enumerator, Fn&& fn) {
        if (!enumerator) return;

        Microsoft::WRL::ComPtr<IMMDevice> device;
        if (FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)) || !device) {
            return;
        }

        Microsoft::WRL::ComPtr<IAudioSessionManager2> mgr;
        if (FAILED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr,
            reinterpret_cast<void**>(mgr.GetAddressOf()))) || !mgr) {
            return;
        }

        Microsoft::WRL::ComPtr<IAudioSessionEnumerator> sessionEnum;
        if (FAILED(mgr->GetSessionEnumerator(&sessionEnum)) || !sessionEnum) {
            return;
        }

        int count = 0;
        sessionEnum->GetCount(&count);
        for (int i = 0; i < count; ++i) {
            Microsoft::WRL::ComPtr<IAudioSessionControl> ctrl;
            if (FAILED(sessionEnum->GetSession(i, &ctrl)) || !ctrl) continue;

            AudioSessionState state = AudioSessionStateExpired;
            if (FAILED(ctrl->GetState(&state)) || state == AudioSessionStateExpired) continue;

            Microsoft::WRL::ComPtr<IAudioSessionControl2> ctrl2;
            if (FAILED(ctrl.As(&ctrl2)) || !ctrl2) continue;

            if (ctrl2->IsSystemSoundsSession() == S_OK) continue;

            DWORD pid = 0;
            if (FAILED(ctrl2->GetProcessId(&pid)) || pid == 0) continue;

            std::wstring name = resolveProcessName(pid);
            if (name.empty()) continue;

            Microsoft::WRL::ComPtr<ISimpleAudioVolume> simpleVol;
            if (FAILED(ctrl.As(&simpleVol)) || !simpleVol) continue;

            fn(name, state == AudioSessionStateActive, simpleVol.Get());
        }
    }
}

bool AppMixer::initialize() {
    HRESULT hr = CoCreateInstance(
        __uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
        IID_PPV_ARGS(&m_enumerator));
    if (FAILED(hr)) return false;

    refresh();
    return true;
}

void AppMixer::shutdown() {
    m_sessions.clear();
    m_enumerator.Reset();
}

void AppMixer::refresh() {
    std::map<std::wstring, AppAudioSession> grouped;

    forEachRenderSession(m_enumerator.Get(),
        [&](const std::wstring& name, bool active, ISimpleAudioVolume* vol) {
            float level = 1.0f;
            BOOL muted = FALSE;
            vol->GetMasterVolume(&level);
            vol->GetMute(&muted);

            auto it = grouped.find(name);
            if (it == grouped.end()) {
                AppAudioSession s;
                s.appName = name;
                s.volume = std::clamp(level, 0.0f, 1.0f);
                s.muted = (muted != FALSE);
                s.isActive = active;
                grouped.emplace(name, std::move(s));
            } else {
                // Prefer active session's state when an app spawns multiple audio streams
                if (active && !it->second.isActive) {
                    it->second.isActive = true;
                    it->second.volume = std::clamp(level, 0.0f, 1.0f);
                    it->second.muted = (muted != FALSE);
                }
            }
        });

    m_sessions.clear();
    m_sessions.reserve(grouped.size());
    for (auto& kv : grouped) {
        m_sessions.push_back(std::move(kv.second));
    }

    // Active apps first, then alphabetical
    std::sort(m_sessions.begin(), m_sessions.end(),
        [](const AppAudioSession& a, const AppAudioSession& b) {
            if (a.isActive != b.isActive) return a.isActive > b.isActive;
            return a.appName < b.appName;
        });

    if (m_sessions.size() > 4) {
        m_sessions.resize(4);
    }
}

void AppMixer::setAppVolume(const std::wstring& appName, float level) {
    float clamped = std::clamp(level, 0.0f, 1.0f);
    forEachRenderSession(m_enumerator.Get(),
        [&](const std::wstring& name, bool, ISimpleAudioVolume* vol) {
            if (name == appName) {
                vol->SetMasterVolume(clamped, nullptr);
                if (clamped > 0.01f) {
                    vol->SetMute(FALSE, nullptr);
                }
            }
        });

    for (auto& s : m_sessions) {
        if (s.appName == appName) {
            s.volume = clamped;
            if (clamped > 0.01f) s.muted = false;
            break;
        }
    }
}

void AppMixer::toggleAppMute(const std::wstring& appName) {
    bool targetMute = true;
    for (const auto& s : m_sessions) {
        if (s.appName == appName) {
            targetMute = !s.muted;
            break;
        }
    }

    forEachRenderSession(m_enumerator.Get(),
        [&](const std::wstring& name, bool, ISimpleAudioVolume* vol) {
            if (name == appName) {
                vol->SetMute(targetMute ? TRUE : FALSE, nullptr);
            }
        });

    for (auto& s : m_sessions) {
        if (s.appName == appName) {
            s.muted = targetMute;
            break;
        }
    }
}