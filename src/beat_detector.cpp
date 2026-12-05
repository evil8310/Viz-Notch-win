#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "beat_detector.hpp"
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <ksmedia.h>
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>

using Microsoft::WRL::ComPtr;

namespace {
    bool isFloatFormat(const WAVEFORMATEX* wf) {
        if (!wf) return false;
        if (wf->wFormatTag == WAVE_FORMAT_IEEE_FLOAT) return true;
        if (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
            wf->cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) {
            const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(wf);
            return IsEqualGUID(ext->SubFormat, KSDATAFORMAT_SUBTYPE_IEEE_FLOAT) != FALSE;
        }
        return false;
    }

    bool isPcm16Format(const WAVEFORMATEX* wf) {
        if (!wf || wf->wBitsPerSample != 16) return false;
        if (wf->wFormatTag == WAVE_FORMAT_PCM) return true;
        if (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE &&
            wf->cbSize >= sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) {
            const auto* ext = reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(wf);
            return IsEqualGUID(ext->SubFormat, KSDATAFORMAT_SUBTYPE_PCM) != FALSE;
        }
        return false;
    }
}

BeatDetector::~BeatDetector() {
    stop();
}

void BeatDetector::start() {
    if (m_running.exchange(true)) return;
    m_rebindRequested = false;
    m_worker = std::thread(&BeatDetector::workerLoop, this);
}

void BeatDetector::stop() {
    m_running = false;
    if (m_worker.joinable()) {
        m_worker.join();
    }
    m_energy.store(0.0f, std::memory_order_relaxed);
    m_bass.store(0.0f, std::memory_order_relaxed);
    m_beat.store(0.0f, std::memory_order_relaxed);
}

void BeatDetector::requestRebind() {
    m_rebindRequested.store(true, std::memory_order_relaxed);
}

void BeatDetector::workerLoop() {
    HRESULT comHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    while (m_running) {
        m_rebindRequested.store(false, std::memory_order_relaxed);

        ComPtr<IMMDeviceEnumerator> enumerator;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                    IID_PPV_ARGS(&enumerator)))) {
            std::this_thread::sleep_for(std::chrono::milliseconds(400));
            continue;
        }

        ComPtr<IMMDevice> device;
        if (FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device)) || !device) {
            std::this_thread::sleep_for(std::chrono::milliseconds(400));
            continue;
        }

        ComPtr<IAudioClient> client;
        if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                    reinterpret_cast<void**>(client.GetAddressOf()))) || !client) {
            std::this_thread::sleep_for(std::chrono::milliseconds(400));
            continue;
        }

        WAVEFORMATEX* mixFmt = nullptr;
        if (FAILED(client->GetMixFormat(&mixFmt)) || !mixFmt) {
            std::this_thread::sleep_for(std::chrono::milliseconds(400));
            continue;
        }

        const bool useFloat = isFloatFormat(mixFmt);
        const bool usePcm16 = isPcm16Format(mixFmt);
        const UINT32 channels = std::max<UINT32>(1, mixFmt->nChannels);
        const float sampleRate = static_cast<float>(std::max<DWORD>(8000, mixFmt->nSamplesPerSec));

        // 2-stage low-pass (~160 Hz) for cleaner bass kick isolation
        const float rc = 1.0f / (2.0f * 3.14159265f * 160.0f);
        const float dtSample = 1.0f / sampleRate;
        const float lpAlpha = dtSample / (rc + dtSample);

        constexpr REFERENCE_TIME kBufferDuration = 30 * 10000; // 30ms low-latency buffer
        HRESULT hr = client->Initialize(
            AUDCLNT_SHAREMODE_SHARED,
            AUDCLNT_STREAMFLAGS_LOOPBACK,
            kBufferDuration, 0, mixFmt, nullptr);

        CoTaskMemFree(mixFmt);
        if (FAILED(hr) || (!useFloat && !usePcm16)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(400));
            continue;
        }

        ComPtr<IAudioCaptureClient> capture;
        if (FAILED(client->GetService(IID_PPV_ARGS(&capture))) || !capture) {
            std::this_thread::sleep_for(std::chrono::milliseconds(400));
            continue;
        }

        if (FAILED(client->Start())) {
            std::this_thread::sleep_for(std::chrono::milliseconds(400));
            continue;
        }

        float lp1 = 0.0f, lp2 = 0.0f;
        float smoothEnergy = 0.0f;
        float smoothBass = 0.0f;
        float bassBaseline = 0.015f;
        float beatEnv = 0.0f;

        while (m_running && !m_rebindRequested.load(std::memory_order_relaxed)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));

            UINT32 packetFrames = 0;
            if (FAILED(capture->GetNextPacketSize(&packetFrames))) {
                break;
            }

            bool gotAudio = false;
            double sumFullSq = 0.0;
            double sumBassSq = 0.0;
            UINT32 totalFrames = 0;

            while (packetFrames > 0) {
                BYTE* data = nullptr;
                UINT32 frames = 0;
                DWORD flags = 0;
                if (FAILED(capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) {
                    packetFrames = 0;
                    break;
                }

                if (frames > 0) {
                    gotAudio = true;
                    if ((flags & AUDCLNT_BUFFERFLAGS_SILENT) == 0 && data) {
                        for (UINT32 f = 0; f < frames; ++f) {
                            float mono = 0.0f;
                            if (useFloat) {
                                const float* s = reinterpret_cast<const float*>(data) + f * channels;
                                for (UINT32 c = 0; c < channels; ++c) mono += s[c];
                            } else {
                                const int16_t* s = reinterpret_cast<const int16_t*>(data) + f * channels;
                                for (UINT32 c = 0; c < channels; ++c) mono += static_cast<float>(s[c]) / 32768.0f;
                            }
                            mono /= static_cast<float>(channels);

                            lp1 += lpAlpha * (mono - lp1);
                            lp2 += lpAlpha * (lp1 - lp2);
                            sumFullSq += static_cast<double>(mono) * mono;
                            sumBassSq += static_cast<double>(lp2) * lp2;
                        }
                    }
                    totalFrames += frames;
                }

                capture->ReleaseBuffer(frames);
                if (FAILED(capture->GetNextPacketSize(&packetFrames))) {
                    packetFrames = 0;
                    break;
                }
            }

            if (gotAudio && totalFrames > 0) {
                float fullRms = static_cast<float>(std::sqrt(sumFullSq / static_cast<double>(totalFrames)));
                float bassRms = static_cast<float>(std::sqrt(sumBassSq / static_cast<double>(totalFrames)));

                float normEnergy = std::clamp(fullRms * 4.0f, 0.0f, 1.0f);
                float normBass   = std::clamp(bassRms * 5.2f, 0.0f, 1.0f);

                // Smooth attack/release (no hard jumping)
                smoothEnergy += (normEnergy - smoothEnergy) * ((normEnergy > smoothEnergy) ? 0.42f : 0.10f);
                smoothBass   += (normBass   - smoothBass)   * ((normBass   > smoothBass)   ? 0.48f : 0.12f);

                // Continuous soft-knee beat onset curve
                bassBaseline += (bassRms - bassBaseline) * 0.04f;
                float excess = std::max(0.0f, bassRms - bassBaseline * 1.08f);
                float rawOnset = std::clamp(excess / std::max(0.018f, bassBaseline * 0.95f), 0.0f, 1.0f);
                float shapedOnset = rawOnset * rawOnset * (3.0f - 2.0f * rawOnset); // smoothstep

                beatEnv = (shapedOnset > beatEnv)
                    ? (beatEnv * 0.35f + shapedOnset * 0.65f)
                    : (beatEnv * 0.91f);
            } else {
                smoothEnergy *= 0.93f;
                smoothBass   *= 0.93f;
                beatEnv      *= 0.91f;
                if (smoothEnergy < 0.0015f) smoothEnergy = 0.0f;
                if (smoothBass   < 0.0015f) smoothBass   = 0.0f;
                if (beatEnv      < 0.0015f) beatEnv      = 0.0f;
            }

            m_energy.store(smoothEnergy, std::memory_order_relaxed);
            m_bass.store(smoothBass, std::memory_order_relaxed);
            m_beat.store(beatEnv, std::memory_order_relaxed);
        }

        client->Stop();
    }

    if (SUCCEEDED(comHr)) {
        CoUninitialize();
    }
}