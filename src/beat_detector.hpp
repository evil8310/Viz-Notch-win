#pragma once
#include <windows.h>
#include <atomic>
#include <thread>

struct BeatAudioFrame {
    float energy = 0.0f; // Overall loudness 0..1
    float bass = 0.0f;   // Low-end (~160 Hz) level 0..1
    float beat = 0.0f;   // Smooth onset pulse 0..1
};

class BeatDetector {
public:
    ~BeatDetector();

    void start();
    void stop();
    void requestRebind();

    BeatAudioFrame getFrame() const {
        return {
            m_energy.load(std::memory_order_relaxed),
            m_bass.load(std::memory_order_relaxed),
            m_beat.load(std::memory_order_relaxed)
        };
    }

    float getEnergy() const { return m_energy.load(std::memory_order_relaxed); }
    float getBeat() const   { return m_beat.load(std::memory_order_relaxed); }

private:
    void workerLoop();

    std::atomic<bool> m_running{ false };
    std::atomic<bool> m_rebindRequested{ false };
    std::atomic<float> m_energy{ 0.0f };
    std::atomic<float> m_bass{ 0.0f };
    std::atomic<float> m_beat{ 0.0f };
    std::thread m_worker;
};