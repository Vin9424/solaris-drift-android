#include "Audio/AudioEngine.h"
#include "Core/Log.h"
#include "Core/Math.h"

#include <cmath>

#if defined(__ANDROID__)
#include <aaudio/AAudio.h>
#endif

namespace nova {

namespace {
#if defined(__ANDROID__)
constexpr const char* kTag = "NOVA_AUDIO";

aaudio_data_callback_result_t AudioDataCallback(AAudioStream* stream, void* userData,
                                                void* audioData, int32_t numFrames) {
    auto* engine = static_cast<AudioEngine*>(userData);
    const f32 sr = static_cast<f32>(AAudioStream_getSampleRate(stream));
    engine->RenderSamples(static_cast<f32*>(audioData), numFrames, sr > 8000.0f ? sr : 48000.0f);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}
#endif
} // namespace

AudioEngine::~AudioEngine() {
    Shutdown();
}

bool AudioEngine::Initialize() {
    if (initialized_) return true;
#if defined(__ANDROID__)
    AAudioStreamBuilder* builder = nullptr;
    if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK || !builder) {
        NOVA_LOGW(kTag, "AAudio_createStreamBuilder failed; running silent");
        return false;
    }
    AAudioStreamBuilder_setDirection(builder, AAUDIO_DIRECTION_OUTPUT);
    AAudioStreamBuilder_setSharingMode(builder, AAUDIO_SHARING_MODE_SHARED);
    AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_FLOAT);
    AAudioStreamBuilder_setChannelCount(builder, 2);
    AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setDataCallback(builder, AudioDataCallback, this);

    AAudioStream* stream = nullptr;
    const aaudio_result_t res = AAudioStreamBuilder_openStream(builder, &stream);
    AAudioStreamBuilder_delete(builder);
    if (res != AAUDIO_OK || !stream) {
        NOVA_LOGW(kTag, "AAudio openStream failed (%d); running silent", static_cast<int>(res));
        return false;
    }
    stream_ = stream;
    sampleRate_ = static_cast<f32>(AAudioStream_getSampleRate(stream));
    if (AAudioStream_requestStart(stream) != AAUDIO_OK) {
        NOVA_LOGW(kTag, "AAudio start failed");
        AAudioStream_close(stream);
        stream_ = nullptr;
        return false;
    }
    initialized_ = true;
    NOVA_LOGI(kTag, "AAudio procedural synth active (%.0f Hz stereo)", sampleRate_);
    return true;
#else
    initialized_ = true;
    return true;
#endif
}

void AudioEngine::Pause() {
#if defined(__ANDROID__)
    if (stream_) {
        AAudioStream_requestPause(static_cast<AAudioStream*>(stream_));
    }
#endif
}

void AudioEngine::Resume() {
#if defined(__ANDROID__)
    if (stream_) {
        AAudioStream_requestStart(static_cast<AAudioStream*>(stream_));
    }
#endif
}

void AudioEngine::Shutdown() {
#if defined(__ANDROID__)
    if (stream_) {
        auto* s = static_cast<AAudioStream*>(stream_);
        AAudioStream_requestStop(s);
        AAudioStream_close(s);
        stream_ = nullptr;
    }
#endif
    initialized_ = false;
}

void AudioEngine::UpdateVehicleState(f32 speedNorm, f32 driftSlip, bool boosting,
                                     bool airborne, f32 rainIntensity) noexcept {
    speedNorm_.store(Clamp(speedNorm, 0.0f, 1.4f), std::memory_order_relaxed);
    driftSlip_.store(Clamp(driftSlip, 0.0f, 1.0f), std::memory_order_relaxed);
    boosting_.store(boosting, std::memory_order_relaxed);
    airborne_.store(airborne, std::memory_order_relaxed);
    rainIntensity_.store(Clamp(rainIntensity, 0.0f, 1.0f), std::memory_order_relaxed);
}

void AudioEngine::TriggerLanding(f32 impactNorm) noexcept {
    pendingLandImpact_.store(Clamp(impactNorm, 0.1f, 1.0f), std::memory_order_relaxed);
}

void AudioEngine::RenderSamples(f32* outStereo, i32 numFrames, f32 sampleRate) noexcept {
    const f32 invSr = 1.0f / (sampleRate > 8000.0f ? sampleRate : 48000.0f);
    if (muted_.load(std::memory_order_relaxed)) {
        for (i32 i = 0; i < numFrames * 2; ++i) outStereo[i] = 0.0f;
        return;
    }

    // Drain one-shot triggers
    if (pendingCrystal_.exchange(0, std::memory_order_relaxed) > 0) crystalTimer_ = 0.28f;
    if (pendingRelay_.exchange(0, std::memory_order_relaxed) > 0)   relayTimer_ = 1.35f;
    if (pendingBoostPad_.exchange(0, std::memory_order_relaxed) > 0) padTimer_ = 0.45f;
    if (pendingBump_.exchange(0, std::memory_order_relaxed) > 0)    bumpTimer_ = 0.14f;
    if (pendingVictory_.exchange(0, std::memory_order_relaxed) > 0) victoryTimer_ = 1.85f;
    const f32 landImp = pendingLandImpact_.exchange(0.0f, std::memory_order_relaxed);
    if (landImp > 0.01f) { landTimer_ = 0.22f; landAmp_ = landImp; }

    const f32 spd = speedNorm_.load(std::memory_order_relaxed);
    const f32 drift = driftSlip_.load(std::memory_order_relaxed);
    const f32 rain = rainIntensity_.load(std::memory_order_relaxed);
    const bool boost = boosting_.load(std::memory_order_relaxed);
    const bool air = airborne_.load(std::memory_order_relaxed);

    const f32 engineFreq = 68.0f + spd * 185.0f + (boost ? 72.0f : 0.0f) + (air ? 25.0f : 0.0f);
    const f32 engineGain = 0.032f + spd * 0.055f + (boost ? 0.045f : 0.0f);

    for (i32 i = 0; i < numFrames; ++i) {
        enginePhase_ += engineFreq * invSr;
        if (enginePhase_ >= 1.0f) enginePhase_ -= 1.0f;
        subPhase_ += (engineFreq * 0.5f) * invSr;
        if (subPhase_ >= 1.0f) subPhase_ -= 1.0f;

        // Crisp electric-turbine dual harmonic tone
        f32 sample = (std::sin(enginePhase_ * kTwoPi) * 0.6f +
                      std::sin(subPhase_ * kTwoPi) * 0.3f +
                      std::sin(enginePhase_ * kTwoPi * 2.0f) * (boost ? 0.28f : 0.08f)) * engineGain;

        // PRNG white noise for drift/wind/rain
        noiseState_ = noiseState_ * 1664525u + 1013904223u;
        const f32 noise = (static_cast<f32>(noiseState_ >> 16) / 32768.0f) - 1.0f;

        // Wind + drift tire hiss + storm rain ambience
        sample += noise * (spd * 0.018f + drift * 0.052f + rain * 0.045f);

        // Crystal sparkle pickup (ascending 2-note chime)
        if (crystalTimer_ > 0.0f) {
            const f32 t = 0.28f - crystalTimer_;
            const f32 freq = t < 0.10f ? 880.0f : 1318.5f;
            const f32 env = crystalTimer_ / 0.28f;
            sample += std::sin(t * freq * kTwoPi) * env * 0.18f;
            crystalTimer_ -= invSr;
        }

        // Solar Relay ignition chord (epic major-9th swell)
        if (relayTimer_ > 0.0f) {
            const f32 t = 1.35f - relayTimer_;
            const f32 env = std::min(1.0f, t * 8.0f) * (relayTimer_ / 1.35f);
            const f32 chord = std::sin(t * 261.6f * kTwoPi) +
                              std::sin(t * 329.6f * kTwoPi) +
                              std::sin(t * 392.0f * kTwoPi) +
                              std::sin(t * 587.3f * kTwoPi) * 0.7f;
            sample += chord * env * 0.08f;
            relayTimer_ -= invSr;
        }

        // Boost pad rising turbine whoosh
        if (padTimer_ > 0.0f) {
            const f32 t = 0.45f - padTimer_;
            const f32 env = padTimer_ / 0.45f;
            sample += std::sin(t * (240.0f + t * 1400.0f) * kTwoPi) * env * 0.14f;
            padTimer_ -= invSr;
        }

        // Landing suspension thump
        if (landTimer_ > 0.0f) {
            const f32 t = 0.22f - landTimer_;
            const f32 env = landTimer_ / 0.22f;
            sample += std::sin(t * (95.0f - t * 220.0f) * kTwoPi) * env * landAmp_ * 0.22f;
            landTimer_ -= invSr;
        }

        // Wall bump
        if (bumpTimer_ > 0.0f) {
            const f32 t = 0.14f - bumpTimer_;
            sample += (std::sin(t * 110.0f * kTwoPi) * 0.7f + noise * 0.3f) * (bumpTimer_ / 0.14f) * 0.20f;
            bumpTimer_ -= invSr;
        }

        // Victory ascending 4-note fanfare
        if (victoryTimer_ > 0.0f) {
            const f32 t = 1.85f - victoryTimer_;
            const f32 note = t < 0.28f ? 523.25f : (t < 0.56f ? 659.25f : (t < 0.84f ? 783.99f : 1046.50f));
            const f32 env = victoryTimer_ / 1.85f;
            sample += (std::sin(t * note * kTwoPi) + 0.35f * std::sin(t * note * 0.5f * kTwoPi)) * env * 0.15f;
            victoryTimer_ -= invSr;
        }

        sample = Clamp(sample, -0.85f, 0.85f);
        outStereo[i * 2 + 0] = sample;
        outStereo[i * 2 + 1] = sample;
    }
}

} // namespace nova
