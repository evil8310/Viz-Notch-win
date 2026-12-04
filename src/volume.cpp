#include "volume.hpp"
#include <algorithm>
#include <atomic>

class VolumeMonitor::EndpointCallback final : public IAudioEndpointVolumeCallback {
public:
    explicit EndpointCallback(VolumeMonitor* owner) : m_owner(owner) {}

    ULONG STDMETHODCALLTYPE AddRef() override {
        return static_cast<ULONG>(++m_refCount);
    }

    ULONG STDMETHODCALLTYPE Release() override {
        ULONG count = static_cast<ULONG>(--m_refCount);
        if (count == 0) delete this;
        return count;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override {
        if (!ppvObject) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IAudioEndpointVolumeCallback)) {
            *ppvObject = static_cast<IAudioEndpointVolumeCallback*>(this);
            AddRef();
            return S_OK;
        }
        *ppvObject = nullptr;
        return E_NOINTERFACE;
    }

    HRESULT STDMETHODCALLTYPE OnNotify(PAUDIO_VOLUME_NOTIFICATION_DATA pNotify) override {
        if (pNotify && m_owner) {
            m_owner->onVolumeEvent(pNotify->fMasterVolume, pNotify->bMuted != FALSE);
        }
        return S_OK;
    }

private:
    std::atomic<LONG> m_refCount{ 1 };
    VolumeMonitor* m_owner = nullptr;
};

class VolumeMonitor::DeviceCallback final : public IMMNotificationClient {
public:
    explicit DeviceCallback(VolumeMonitor* owner) : m_owner(owner) {}

    ULONG STDMETHODCALLTYPE AddRef() override {
        return static_cast<ULONG>(++m_refCount);
    }

    ULONG STDMETHODCALLTYPE Release() override {
        ULONG count = static_cast<ULONG>(--m_refCount);
        if (count == 0) delete this;
        return count;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppvObject) override {
        if (!ppvObject) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IMMNotificationClient)) {
            *ppvObject = static_cast<IMMNotificationClient*>(this);
            AddRef();
            return S_OK;
        }
        *ppvObject = nullptr;
        return E_NOINTERFACE;
    }

    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }

    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) override {
        if (flow == eRender && role == eConsole && m_owner) {
            m_owner->onDeviceChanged();
        }
        return S_OK;
    }

private:
    std::atomic<LONG> m_refCount{ 1 };
    VolumeMonitor* m_owner = nullptr;
};

VolumeMonitor::~VolumeMonitor() {
    shutdown();
}

bool VolumeMonitor::initialize(HWND notifyHwnd) {
    m_notifyHwnd = notifyHwnd;

    HRESULT hr = CoCreateInstance(
        __uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
        IID_PPV_ARGS(&m_enumerator));
    if (FAILED(hr)) return false;

    m_volCallback.Attach(new EndpointCallback(this));
    m_devCallback.Attach(new DeviceCallback(this));
    m_enumerator->RegisterEndpointNotificationCallback(m_devCallback.Get());

    rebindDefaultDevice();
    return true;
}

void VolumeMonitor::shutdown() {
    if (m_endpointVolume && m_volCallback) {
        m_endpointVolume->UnregisterControlChangeNotify(m_volCallback.Get());
    }
    m_endpointVolume.Reset();

    if (m_enumerator && m_devCallback) {
        m_enumerator->UnregisterEndpointNotificationCallback(m_devCallback.Get());
    }
    m_enumerator.Reset();
    m_volCallback.Reset();
    m_devCallback.Reset();
    m_notifyHwnd = nullptr;
}

void VolumeMonitor::rebindDefaultDevice() {
    if (!m_enumerator) return;

    if (m_endpointVolume && m_volCallback) {
        m_endpointVolume->UnregisterControlChangeNotify(m_volCallback.Get());
    }
    m_endpointVolume.Reset();

    Microsoft::WRL::ComPtr<IMMDevice> device;
    if (FAILED(m_enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)) || !device) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_snapshot.valid = false;
        return;
    }

    if (FAILED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr,
            reinterpret_cast<void**>(m_endpointVolume.GetAddressOf())))) {
        return;
    }

    if (m_volCallback) {
        m_endpointVolume->RegisterControlChangeNotify(m_volCallback.Get());
    }

    float level = 0.0f;
    BOOL muted = FALSE;
    m_endpointVolume->GetMasterVolumeLevelScalar(&level);
    m_endpointVolume->GetMute(&muted);

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_snapshot.level = std::clamp(level, 0.0f, 1.0f);
        m_snapshot.muted = (muted != FALSE);
        m_snapshot.valid = true;
    }
}

VolumeSnapshot VolumeMonitor::getSnapshot() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_snapshot;
}

void VolumeMonitor::adjustVolume(float delta) {
    if (!m_endpointVolume) return;

    float current = 0.0f;
    if (FAILED(m_endpointVolume->GetMasterVolumeLevelScalar(&current))) return;

    float next = std::clamp(current + delta, 0.0f, 1.0f);
    if (delta > 0.0f) {
        m_endpointVolume->SetMute(FALSE, nullptr);
    }
    m_endpointVolume->SetMasterVolumeLevelScalar(next, nullptr);
}

void VolumeMonitor::toggleMute() {
    if (!m_endpointVolume) return;
    BOOL muted = FALSE;
    if (SUCCEEDED(m_endpointVolume->GetMute(&muted))) {
        m_endpointVolume->SetMute(muted ? FALSE : TRUE, nullptr);
    }
}

void VolumeMonitor::onVolumeEvent(float level, bool muted) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_snapshot.level = std::clamp(level, 0.0f, 1.0f);
        m_snapshot.muted = muted;
        m_snapshot.valid = true;
    }
    if (m_notifyHwnd) {
        PostMessageW(m_notifyHwnd, WM_VOLUME_UPDATED, 0, 0);
    }
}

void VolumeMonitor::onDeviceChanged() {
    if (m_notifyHwnd) {
        PostMessageW(m_notifyHwnd, WM_AUDIO_DEVICE_CHANGED, 0, 0);
    }
}