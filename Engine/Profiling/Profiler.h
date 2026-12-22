#pragma once

#include "Core/Timer.h"
#include "Core/Types.h"
#include "Platform/DeviceInfo.h"
#include <array>

namespace nova {

struct FrameStats {
    f32 fps = 0.0f;
    f32 frameTimeMs = 0.0f;
    f32 avgFrameTimeMs = 0.0f;
    f32 minFrameTimeMs = 0.0f;
    f32 maxFrameTimeMs = 0.0f;
    f32 cpuUpdateMs = 0.0f;
    u32 drawCalls = 0;
    u32 culledObjects = 0;
    u64 triangleCount = 0;
    f32 ramUsedMB = 0.0f;
    f32 vramTrackedMB = 0.0f;
    u32 targetFps = 60;
    ThermalStatus thermalStatus = ThermalStatus::None;
};

class Profiler {
public:
    static constexpr std::size_t kHistorySize = 60;

    void BeginFrame() noexcept;
    void EndFrame(f32 cpuUpdateMs, u32 drawCalls, u32 culledObjects, u64 triangleCount) noexcept;
    void SetTargetFps(u32 fps) noexcept;
    void SetThermalStatus(ThermalStatus status) noexcept { stats_.thermalStatus = status; }
    void SleepForFramePace() const noexcept;

    [[nodiscard]] const FrameStats& Stats() const noexcept { return stats_; }
    [[nodiscard]] u32 TargetFps() const noexcept { return stats_.targetFps; }
    [[nodiscard]] u64 TargetFrameNs() const noexcept;

private:
    std::array<f32, kHistorySize> frameTimesMs_{};
    std::size_t historyIndex_ = 0;
    std::size_t historyCount_ = 0;
    u64 frameStartNs_ = 0;
    f64 statsRefreshAccum_ = 0.0;
    FrameStats stats_{};
};

} // namespace nova
