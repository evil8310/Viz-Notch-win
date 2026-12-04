#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "audio_status.hpp"
#include <audiopolicy.h>
#include <propidl.h>
#include <algorithm>
#include <cwchar>
#include <cwctype>

namespace {
    // Explicit PROPERTYKEYs avoid initguid.h / LNK2001 issues across translation units
    constexpr PROPERTYKEY kPkeyDeviceFriendlyName = {
        { 0xa45c254e, 0xdf1c, 0x4efd, { 0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0 } }, 14
    };
    constexpr PROPERTYKEY kPkeyAudioEndpointFormFactor = {
        { 0x1da5d803, 0xd492, 0x4edd, { 0x8c, 0x23, 0xe0, 0xc0, 0xff, 0xee, 0x7f, 0x0e } }, 0
    };

    std::wstring toLowerCopy(const std::wstring& s) {
        std::wstring out = s;
        std::transform(out.begin(), out.end(), out.begin(),
            [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
        return out;
    }

    std::wstring cleanDeviceName(const std::wstring& raw) {
        if (raw.empty()) return L"";

        std::wstring name = raw;
        // Extract inner name from Windows patterns like "Headphones (AirPods Pro Stereo)"
        auto openParen = name.find(L'(');
        auto closeParen = name.rfind(L')');
        if (openParen != std::wstring::npos && closeParen != std::wstring::npos && closeParen > openParen + 1) {
            std::wstring prefix = toLowerCopy(name.substr(0, openParen));
            if (prefix.find(L"headphone") != std::wstring::npos ||
                prefix.find(L"headset") != std::wstring::npos ||
                prefix.find(L"earphone") != std::wstring::npos ||
                prefix.find(L"speakers") != std::wstring::npos) {
                name = name.substr(openParen + 1, closeParen - openParen - 1);
            }
        }

        // Strip common Bluetooth profile suffixes
        const wchar_t* suffixes[] = {
            L" Hands-Free AG Audio",
            L" Hands-Free",
            L" Stereo",
            L" Audio"
        };
        for (const wchar_t* suf : suffixes) {
            size_t sufLen = std::wcslen(suf);
            if (name.size() > sufLen &&
                _wcsicmp(name.c_str() + name.size() - sufLen, suf) == 0) {
                name.resize(name.size() - sufLen);
            }
        }

        while (!name.empty() && name.back() == L' ') name.pop_back();
        return name.empty() ? raw : name;
    }

    AudioDeviceKind classifyDevice(const std::wstring& rawName, UINT formFactor) {
        std::wstring lower = toLowerCopy(rawName);

        // AirPods / TWS / in-ear earbuds
        if (lower.find(L"airpods") != std::wstring::npos ||
            lower.find(L"earpods") != std::wstring::npos ||
            lower.find(L"earbuds") != std::wstring::npos ||
            lower.find(L"earphone") != std::wstring::npos ||
            lower.find(L"galaxy buds") != std::wstring::npos ||
            lower.find(L"pixel buds") != std::wstring::npos ||
            lower.find(L"freebuds") != std::wstring::npos ||
            lower.find(L"buds") != std::wstring::npos ||
            lower.find(L"pods") != std::wstring::npos ||
            lower.find(L"wf-") != std::wstring::npos ||
            lower.find(L"tws") != std::wstring::npos) {
            return AudioDeviceKind::Earbuds;
        }

        // Over-ear headphones / headsets (formFactor 3 = Headphones, 5 = Headset)
        if (formFactor == Headphones || formFactor == Headset ||
            lower.find(L"headphone") != std::wstring::npos ||
            lower.find(L"headset") != std::wstring::npos ||
            lower.find(L"wh-") != std::wstring::npos ||
            lower.find(L"bluetooth") != std::wstring::npos ||
            lower.find(L"hands-free") != std::wstring::npos) {
            return AudioDeviceKind::Headphones;
        }

        return AudioDeviceKind::Speaker;
    }

    std::wstring processNameFromPid(DWORD pid) {
        if (pid == 0) return L"";
        HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!hProc) return L"";

        wchar_t path[MAX_PATH] = {};
        DWORD size = ARRAYSIZE(path);
        std::wstring result;
        if (QueryFullProcessImageNameW(hProc, 0, path, &size)) {
            result = path;
            if (auto slash = result.find_last_of(L"\\/"); slash != std::wstring::npos) {
                result = result.substr(slash + 1);
            }
            if (result.size() > 4 && _wcsicmp(result.c_str() + result.size() - 4, L".exe") == 0) {
                result.resize(result.size() - 4);
            }
            if (!result.empty()) {
                result[0] = static_cast<wchar_t>(std::towupper(result[0]));
            }
        }
        CloseHandle(hProc);
        return result;
    }

    std::wstring formatWebcamAppName(const std::wstring& keyName, bool isNonPackaged) {
        std::wstring name = keyName;
        if (isNonPackaged) {
            if (auto hash = name.find_last_of(L'#'); hash != std::wstring::npos) {
                name = name.substr(hash + 1);
            }
            if (name.size() > 4 && _wcsicmp(name.c_str() + name.size() - 4, L".exe") == 0) {
                name.resize(name.size() - 4);
            }
        } else {
            if (auto underscore = name.find(L'_'); underscore != std::wstring::npos) {
                name = name.substr(0, underscore);
            }
            constexpr const wchar_t* kMsPrefix = L"Microsoft.";
            if (name.rfind(kMsPrefix, 0) == 0) {
                name = name.substr(10);
            }
        }
        if (!name.empty()) {
            name[0] = static_cast<wchar_t>(std::towupper(name[0]));
        }
        return name;
    }

    bool scanWebcamConsentKey(const wchar_t* subPath, bool isNonPackaged, std::wstring& outApp) {
        HKEY hParent = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, subPath, 0, KEY_READ, &hParent) != ERROR_SUCCESS) {
            return false;
        }

        bool found = false;
        wchar_t childName[512] = {};
        for (DWORD idx = 0; !found; ++idx) {
            DWORD nameLen = ARRAYSIZE(childName);
            LONG rc = RegEnumKeyExW(hParent, idx, childName, &nameLen, nullptr, nullptr, nullptr, nullptr);
            if (rc != ERROR_SUCCESS) break;

            if (!isNonPackaged && _wcsicmp(childName, L"NonPackaged") == 0) continue;

            HKEY hChild = nullptr;
            if (RegOpenKeyExW(hParent, childName, 0, KEY_READ, &hChild) == ERROR_SUCCESS) {
                UINT64 startVal = 0;
                UINT64 stopVal = 1;
                DWORD sizeStart = sizeof(startVal);
                DWORD sizeStop = sizeof(stopVal);
                DWORD typeStart = 0, typeStop = 0;

                bool hasStart = (RegQueryValueExW(hChild, L"LastUsedTimeStart", nullptr, &typeStart,
                                    reinterpret_cast<LPBYTE>(&startVal), &sizeStart) == ERROR_SUCCESS) &&
                                (typeStart == REG_QWORD);
                bool hasStop  = (RegQueryValueExW(hChild, L"LastUsedTimeStop", nullptr, &typeStop,
                                    reinterpret_cast<LPBYTE>(&stopVal), &sizeStop) == ERROR_SUCCESS) &&
                                (typeStop == REG_QWORD);

                if (hasStart && hasStop && startVal > 0 && stopVal == 0) {
                    found = true;
                    outApp = formatWebcamAppName(childName, isNonPackaged);
                }
                RegCloseKey(hChild);
            }
        }

        RegCloseKey(hParent);
        return found;
    }
}

bool AudioStatusMonitor::initialize() {
    HRESULT hr = CoCreateInstance(
        __uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
        IID_PPV_ARGS(&m_enumerator));
    if (FAILED(hr)) return false;

    pollOutputDevice();
    pollMicrophone();
    pollCamera();
    return true;
}

void AudioStatusMonitor::shutdown() {
    m_enumerator.Reset();
}

AudioDeviceEvent AudioStatusMonitor::pollOutputDevice() {
    if (!m_enumerator) return AudioDeviceEvent::None;

    Microsoft::WRL::ComPtr<IMMDevice> device;
    if (FAILED(m_enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)) || !device) {
        return AudioDeviceEvent::None;
    }

    LPWSTR rawId = nullptr;
    std::wstring deviceId;
    if (SUCCEEDED(device->GetId(&rawId)) && rawId) {
        deviceId = rawId;
        CoTaskMemFree(rawId);
    }

    std::wstring friendlyName;
    UINT formFactor = UnknownFormFactor;

    Microsoft::WRL::ComPtr<IPropertyStore> store;
    if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &store)) && store) {
        PROPVARIANT varName;
        PropVariantInit(&varName);
        if (SUCCEEDED(store->GetValue(kPkeyDeviceFriendlyName, &varName)) &&
            varName.vt == VT_LPWSTR && varName.pwszVal) {
            friendlyName = varName.pwszVal;
        }
        PropVariantClear(&varName);

        PROPVARIANT varForm;
        PropVariantInit(&varForm);
        if (SUCCEEDED(store->GetValue(kPkeyAudioEndpointFormFactor, &varForm)) &&
            varForm.vt == VT_UI4) {
            formFactor = varForm.ulVal;
        }
        PropVariantClear(&varForm);
    }

    AudioDeviceKind nextKind = classifyDevice(friendlyName, formFactor);
    bool nextPersonal = (nextKind != AudioDeviceKind::Speaker);
    std::wstring nextName = cleanDeviceName(friendlyName);

    if (!m_deviceInitialized) {
        m_deviceInitialized = true;
        m_lastDeviceId = deviceId;
        m_snapshot.deviceKind = nextKind;
        m_snapshot.deviceName = nextName;
        m_snapshot.isPersonalDevice = nextPersonal;
        return AudioDeviceEvent::None;
    }

    bool changed = (deviceId != m_lastDeviceId) ||
                   (nextKind != m_snapshot.deviceKind) ||
                   (nextName != m_snapshot.deviceName);
    if (!changed) return AudioDeviceEvent::None;

    bool wasPersonal = m_snapshot.isPersonalDevice;
    m_lastDeviceId = deviceId;
    m_snapshot.deviceKind = nextKind;
    m_snapshot.deviceName = nextName;
    m_snapshot.isPersonalDevice = nextPersonal;

    if (nextPersonal) {
        return AudioDeviceEvent::PersonalDeviceConnected;
    }
    if (wasPersonal && !nextPersonal) {
        return AudioDeviceEvent::PersonalDeviceDisconnected;
    }
    return AudioDeviceEvent::None;
}

bool AudioStatusMonitor::pollMicrophone() {
    if (!m_enumerator) return false;

    bool foundActive = false;
    std::wstring activeApp;

    Microsoft::WRL::ComPtr<IMMDeviceCollection> collection;
    if (SUCCEEDED(m_enumerator->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &collection)) && collection) {
        UINT devCount = 0;
        collection->GetCount(&devCount);

        for (UINT d = 0; d < devCount && !foundActive; ++d) {
            Microsoft::WRL::ComPtr<IMMDevice> dev;
            if (FAILED(collection->Item(d, &dev)) || !dev) continue;

            Microsoft::WRL::ComPtr<IAudioSessionManager2> mgr;
            if (FAILED(dev->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr,
                reinterpret_cast<void**>(mgr.GetAddressOf()))) || !mgr) continue;

            Microsoft::WRL::ComPtr<IAudioSessionEnumerator> sessionEnum;
            if (FAILED(mgr->GetSessionEnumerator(&sessionEnum)) || !sessionEnum) continue;

            int sessionCount = 0;
            sessionEnum->GetCount(&sessionCount);

            for (int i = 0; i < sessionCount; ++i) {
                Microsoft::WRL::ComPtr<IAudioSessionControl> ctrl;
                if (FAILED(sessionEnum->GetSession(i, &ctrl)) || !ctrl) continue;

                AudioSessionState state = AudioSessionStateInactive;
                if (SUCCEEDED(ctrl->GetState(&state)) && state == AudioSessionStateActive) {
                    foundActive = true;
                    Microsoft::WRL::ComPtr<IAudioSessionControl2> ctrl2;
                    if (SUCCEEDED(ctrl.As(&ctrl2)) && ctrl2) {
                        DWORD pid = 0;
                        if (SUCCEEDED(ctrl2->GetProcessId(&pid)) && pid != 0) {
                            activeApp = processNameFromPid(pid);
                        }
                    }
                    break;
                }
            }
        }
    }

    bool changed = (foundActive != m_snapshot.micActive) || (activeApp != m_snapshot.micAppName);
    m_snapshot.micActive = foundActive;
    m_snapshot.micAppName = activeApp;
    return changed;
}

bool AudioStatusMonitor::pollCamera() {
    std::wstring activeApp;
    bool foundActive =
        scanWebcamConsentKey(
            L"Software\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore\\webcam\\NonPackaged",
            true, activeApp) ||
        scanWebcamConsentKey(
            L"Software\\Microsoft\\Windows\\CurrentVersion\\CapabilityAccessManager\\ConsentStore\\webcam",
            false, activeApp);

    bool changed = (foundActive != m_snapshot.camActive) || (activeApp != m_snapshot.camAppName);
    m_snapshot.camActive = foundActive;
    m_snapshot.camAppName = activeApp;
    return changed;
}