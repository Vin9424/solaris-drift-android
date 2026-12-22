#pragma once

#include "Core/Types.h"
#include <atomic>

namespace nova {

// Real-time low-latency procedural Android AAudio synthesizer (zero audio file assets required).
// Host Linux builds compile this as a safe state-tracking no-op.
class AudioEngine {
public:
    AudioEngine() = default;
    ~AudioEngine();

    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    bool Initialize();
    void Pause();
    void Resume();
    void Shutdown();

    void SetMuted(bool muted) noexcept { muted_.store(muted, std::memory_order_relaxed); }
    void ToggleMute() noexcept { muted_.store(!muted_.load(std::memory_order_relaxed), std::memory_order_relaxed); }
    [[nodiscard]] bool IsMuted() const noexcept { return muted_.load(std::memory_order_relaxed); }

    void UpdateVehicleState(f32 speedNorm, f32 driftSlip, bool boosting, bool airborne, f32 rainIntensity) noexcept;

    void TriggerCrystalPickup() noexcept { pendingCrystal_.fetch_add(1, std::memory_order_relaxed); }
    void TriggerRelayActivated() noexcept { pendingRelay_.fetch_add(1, std::memory_order_relaxed); }
    void TriggerBoostPad() noexcept { pendingBoostPad_.fetch_add(1, std::memory_order_relaxed); }
    void TriggerLanding(f32 impactNorm) noexcept;
    void TriggerBump() noexcept { pendingBump_.fetch_add(1, std::memory_order_relaxed); }
    void TriggerVictory() noexcept { pendingVictory_.fetch_add(1, std::memory_order_relaxed); }

    // Called from AAudio RT callback (public for static trampoline)
    void RenderSamples(f32* outStereo, i32 numFrames, f32 sampleRate) noexcept;

private:
    void* stream_ = nullptr; // Opaque AAudioStream* on Android
    f32 sampleRate_ = 48000.0f;
    bool initialized_ = false;

    std::atomic<bool> muted_{false};
    std::atomic<f32> speedNorm_{0.0f};
    std::atomic<f32> driftSlip_{0.0f};
    std::atomic<f32> rainIntensity_{0.0f};
    std::atomic<bool> boosting_{false};
    std::atomic<bool> airborne_{false};

    std::atomic<u32> pendingCrystal_{0};
    std::atomic<u32> pendingRelay_{0};
    std::atomic<u32> pendingBoostPad_{0};
    std::atomic<u32> pendingBump_{0};
    std::atomic<u32> pendingVictory_{0};
    std::atomic<f32> pendingLandImpact_{0.0f};

    // DSP synth state (RT thread only)
    f32 enginePhase_ = 0.0f;
    f32 subPhase_ = 0.0f;
    f32 crystalTimer_ = 0.0f;
    f32 relayTimer_ = 0.0f;
    f32 padTimer_ = 0.0f;
    f32 landTimer_ = 0.0f;
    f32 bumpTimer_ = 0.0f;
    f32 victoryTimer_ = 0.0f;
    f32 landAmp_ = 0.0f;
    u32 noiseState_ = 0x12345678u;
};

} // namespace nova
