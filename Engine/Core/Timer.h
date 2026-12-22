#pragma once

#include "Core/Types.h"
#include <chrono>

namespace nova {

class Timer {
public:
    using Clock = std::chrono::steady_clock;

    Timer() noexcept : start_(Clock::now()), last_(start_) {}

    void Reset() noexcept {
        start_ = Clock::now();
        last_ = start_;
    }

    // Returns clamped delta time in seconds since last Tick()
    f32 Tick(f32 maxDeltaSeconds = 0.1f) noexcept {
        const auto now = Clock::now();
        const std::chrono::duration<f64> diff = now - last_;
        last_ = now;
        f32 dt = static_cast<f32>(diff.count());
        if (dt < 0.0f) dt = 0.0f;
        if (dt > maxDeltaSeconds) dt = maxDeltaSeconds;
        return dt;
    }

    [[nodiscard]] f64 ElapsedSeconds() const noexcept {
        const std::chrono::duration<f64> diff = Clock::now() - start_;
        return diff.count();
    }

    static u64 NowNanoseconds() noexcept {
        return static_cast<u64>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(
                Clock::now().time_since_epoch())
                .count());
    }

private:
    Clock::time_point start_;
    Clock::time_point last_;
};

} // namespace nova
