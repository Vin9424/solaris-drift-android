#pragma once

#include "Core/Types.h"
#include <atomic>
#include <functional>
#include <vector>

namespace nova {

enum class MemoryCategory : u8 {
    General = 0,
    Renderer,
    VulkanGpu,
    Textures,
    Meshes,
    WorldStreaming,
    Physics,
    Audio,
    AI,
    Count
};

// Fast bump/arena allocator for transient per-frame allocations (zero malloc churn)
class ArenaAllocator {
public:
    explicit ArenaAllocator(std::size_t capacityBytes);
    ~ArenaAllocator();

    ArenaAllocator(const ArenaAllocator&) = delete;
    ArenaAllocator& operator=(const ArenaAllocator&) = delete;

    void* Allocate(std::size_t bytes, std::size_t alignment = 16) noexcept;
    void Reset() noexcept { offset_ = 0; }

    [[nodiscard]] std::size_t UsedBytes() const noexcept { return offset_; }
    [[nodiscard]] std::size_t CapacityBytes() const noexcept { return capacity_; }

private:
    u8* buffer_ = nullptr;
    std::size_t capacity_ = 0;
    std::size_t offset_ = 0;
};

using LowMemoryCallback = std::function<void(i32 trimLevel)>;

// Thread-safe global CPU/GPU budget and allocation tracker
class MemoryTracker {
public:
    static MemoryTracker& Instance() noexcept;

    void RecordAlloc(MemoryCategory category, u64 bytes) noexcept;
    void RecordFree(MemoryCategory category, u64 bytes) noexcept;

    void SetCategoryBudget(MemoryCategory category, u64 budgetBytes) noexcept;
    [[nodiscard]] u64 CategoryUsage(MemoryCategory category) const noexcept;
    [[nodiscard]] u64 CategoryBudget(MemoryCategory category) const noexcept;
    [[nodiscard]] u64 TotalUsage() const noexcept;
    [[nodiscard]] u64 PeakUsage() const noexcept;

    void RegisterLowMemoryCallback(LowMemoryCallback cb);
    void NotifyLowMemory(i32 trimLevel);
    [[nodiscard]] i32 LastTrimLevel() const noexcept { return lastTrimLevel_.load(std::memory_order_relaxed); }

    static u64 QueryProcessRssBytes() noexcept;

    void ResetForTests() noexcept;

private:
    MemoryTracker();

    static constexpr std::size_t kCount = static_cast<std::size_t>(MemoryCategory::Count);
    std::atomic<u64> usage_[kCount]{};
    std::atomic<u64> budgets_[kCount]{};
    std::atomic<u64> totalUsage_{0};
    std::atomic<u64> peakUsage_{0};
    std::atomic<i32> lastTrimLevel_{0};
    std::vector<LowMemoryCallback> callbacks_{};
};

} // namespace nova
