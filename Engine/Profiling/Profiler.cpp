#include "Profiling/Profiler.h"
#include "Core/Memory.h"
#include <algorithm>
#include <chrono>
#include <thread>

namespace nova {

void Profiler::BeginFrame() noexcept {
    frameStartNs_ = Timer::NowNanoseconds();
}

void Profiler::SetTargetFps(u32 fps) noexcept {
    if (fps == 30 || fps == 45 || fps == 60 || fps == 90 || fps == 120) {
        stats_.targetFps = fps;
    } else {
        stats_.targetFps = 60;
    }
}

u64 Profiler::TargetFrameNs() const noexcept {
    return stats_.targetFps > 0 ? (1'000'000'000ull / stats_.targetFps) : 16'666'667ull;
}

void Profiler::EndFrame(f32 cpuUpdateMs, u32 drawCalls, u32 culledObjects, u64 triangleCount) noexcept {
    const u64 nowNs = Timer::NowNanoseconds();
    const f32 dtMs = frameStartNs_ > 0 && nowNs > frameStartNs_
                         ? static_cast<f32>(nowNs - frameStartNs_) / 1'000'000.0f
                         : 16.667f;

    frameTimesMs_[historyIndex_] = dtMs;
    historyIndex_ = (historyIndex_ + 1) % kHistorySize;
    if (historyCount_ < kHistorySize) ++historyCount_;

    f32 sum = 0.0f;
    f32 mn = dtMs;
    f32 mx = dtMs;
    for (std::size_t i = 0; i < historyCount_; ++i) {
        const f32 v = frameTimesMs_[i];
        sum += v;
        mn = std::min(mn, v);
        mx = std::max(mx, v);
    }

    const f32 avg = historyCount_ > 0 ? (sum / static_cast<f32>(historyCount_)) : dtMs;
    stats_.frameTimeMs = dtMs;
    stats_.avgFrameTimeMs = avg;
    stats_.minFrameTimeMs = mn;
    stats_.maxFrameTimeMs = mx;
    stats_.fps = avg > 0.01f ? (1000.0f / avg) : 0.0f;
    stats_.cpuUpdateMs = cpuUpdateMs;
    stats_.drawCalls = drawCalls;
    stats_.culledObjects = culledObjects;
    stats_.triangleCount = triangleCount;

    statsRefreshAccum_ += dtMs;
    if (statsRefreshAccum_ >= 250.0 || stats_.ramUsedMB == 0.0f) {
        statsRefreshAccum_ = 0.0;
        const u64 rss = MemoryTracker::QueryProcessRssBytes();
        stats_.ramUsedMB = static_cast<f32>(rss) / (1024.0f * 1024.0f);
        stats_.vramTrackedMB = static_cast<f32>(MemoryTracker::Instance().CategoryUsage(MemoryCategory::VulkanGpu)) /
                               (1024.0f * 1024.0f);
    }
}

void Profiler::SleepForFramePace() const noexcept {
    if (frameStartNs_ == 0 || stats_.targetFps >= 120) return;
    const u64 targetNs = TargetFrameNs();
    const u64 elapsedNs = Timer::NowNanoseconds() - frameStartNs_;
    if (elapsedNs + 500'000ull < targetNs) {
        const u64 sleepNs = targetNs - elapsedNs - 250'000ull;
        std::this_thread::sleep_for(std::chrono::nanoseconds(sleepNs));
    }
}

} // namespace nova
