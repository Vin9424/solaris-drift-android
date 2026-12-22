#include "Core/Memory.h"
#include "Core/Log.h"

#include <cstdlib>
#include <fstream>
#include <string>

#if defined(__unix__) || defined(__ANDROID__)
#include <unistd.h>
#endif

namespace nova {

ArenaAllocator::ArenaAllocator(std::size_t capacityBytes)
    : capacity_(capacityBytes) {
    if (capacity_ > 0) {
        buffer_ = static_cast<u8*>(std::malloc(capacity_));
        if (buffer_) {
            MemoryTracker::Instance().RecordAlloc(MemoryCategory::General, capacity_);
        } else {
            capacity_ = 0;
        }
    }
}

ArenaAllocator::~ArenaAllocator() {
    if (buffer_) {
        std::free(buffer_);
        MemoryTracker::Instance().RecordFree(MemoryCategory::General, capacity_);
        buffer_ = nullptr;
    }
}

void* ArenaAllocator::Allocate(std::size_t bytes, std::size_t alignment) noexcept {
    if (!buffer_ || bytes == 0 || alignment == 0) return nullptr;
    const std::size_t mask = alignment - 1;
    const std::size_t alignedOffset = (offset_ + mask) & ~mask;
    if (alignedOffset > capacity_ || bytes > capacity_ - alignedOffset) {
        return nullptr;
    }
    void* ptr = buffer_ + alignedOffset;
    offset_ = alignedOffset + bytes;
    return ptr;
}

MemoryTracker::MemoryTracker() {
    // Sensible mobile baseline budgets (configurable per device RAM tier)
    SetCategoryBudget(MemoryCategory::General, 128ull * 1024 * 1024);
    SetCategoryBudget(MemoryCategory::Renderer, 64ull * 1024 * 1024);
    SetCategoryBudget(MemoryCategory::VulkanGpu, 512ull * 1024 * 1024);
    SetCategoryBudget(MemoryCategory::Textures, 256ull * 1024 * 1024);
    SetCategoryBudget(MemoryCategory::Meshes, 128ull * 1024 * 1024);
    SetCategoryBudget(MemoryCategory::WorldStreaming, 256ull * 1024 * 1024);
    SetCategoryBudget(MemoryCategory::Physics, 64ull * 1024 * 1024);
    SetCategoryBudget(MemoryCategory::Audio, 32ull * 1024 * 1024);
    SetCategoryBudget(MemoryCategory::AI, 32ull * 1024 * 1024);
}

MemoryTracker& MemoryTracker::Instance() noexcept {
    static MemoryTracker instance;
    return instance;
}

void MemoryTracker::RecordAlloc(MemoryCategory category, u64 bytes) noexcept {
    const auto idx = static_cast<std::size_t>(category);
    if (idx >= kCount) return;
    usage_[idx].fetch_add(bytes, std::memory_order_relaxed);
    const u64 total = totalUsage_.fetch_add(bytes, std::memory_order_relaxed) + bytes;
    u64 prevPeak = peakUsage_.load(std::memory_order_relaxed);
    while (total > prevPeak && !peakUsage_.compare_exchange_weak(prevPeak, total, std::memory_order_relaxed)) {
    }
}

void MemoryTracker::RecordFree(MemoryCategory category, u64 bytes) noexcept {
    const auto idx = static_cast<std::size_t>(category);
    if (idx >= kCount) return;
    u64 curCat = usage_[idx].load(std::memory_order_relaxed);
    while (curCat > 0) {
        const u64 next = curCat > bytes ? curCat - bytes : 0;
        if (usage_[idx].compare_exchange_weak(curCat, next, std::memory_order_relaxed)) break;
    }
    u64 curTot = totalUsage_.load(std::memory_order_relaxed);
    while (curTot > 0) {
        const u64 next = curTot > bytes ? curTot - bytes : 0;
        if (totalUsage_.compare_exchange_weak(curTot, next, std::memory_order_relaxed)) break;
    }
}

void MemoryTracker::SetCategoryBudget(MemoryCategory category, u64 budgetBytes) noexcept {
    const auto idx = static_cast<std::size_t>(category);
    if (idx < kCount) budgets_[idx].store(budgetBytes, std::memory_order_relaxed);
}

u64 MemoryTracker::CategoryUsage(MemoryCategory category) const noexcept {
    const auto idx = static_cast<std::size_t>(category);
    return idx < kCount ? usage_[idx].load(std::memory_order_relaxed) : 0;
}

u64 MemoryTracker::CategoryBudget(MemoryCategory category) const noexcept {
    const auto idx = static_cast<std::size_t>(category);
    return idx < kCount ? budgets_[idx].load(std::memory_order_relaxed) : 0;
}

u64 MemoryTracker::TotalUsage() const noexcept {
    return totalUsage_.load(std::memory_order_relaxed);
}

u64 MemoryTracker::PeakUsage() const noexcept {
    return peakUsage_.load(std::memory_order_relaxed);
}

void MemoryTracker::RegisterLowMemoryCallback(LowMemoryCallback cb) {
    if (cb) callbacks_.push_back(std::move(cb));
}

void MemoryTracker::NotifyLowMemory(i32 trimLevel) {
    lastTrimLevel_.store(trimLevel, std::memory_order_relaxed);
    NOVA_LOGW("NOVA_MEM", "Low-memory notification received (trimLevel=%d, tracked=%.2f MB)",
              trimLevel, static_cast<double>(TotalUsage()) / (1024.0 * 1024.0));
    for (const auto& cb : callbacks_) {
        cb(trimLevel);
    }
}

u64 MemoryTracker::QueryProcessRssBytes() noexcept {
#if defined(__unix__) || defined(__ANDROID__)
    std::ifstream statm("/proc/self/statm");
    if (!statm.is_open()) return 0;
    u64 sizePages = 0;
    u64 residentPages = 0;
    statm >> sizePages >> residentPages;
    const long pageSize = ::sysconf(_SC_PAGESIZE);
    if (pageSize <= 0) return 0;
    return residentPages * static_cast<u64>(pageSize);
#else
    return 0;
#endif
}

void MemoryTracker::ResetForTests() noexcept {
    for (auto& u : usage_) u.store(0, std::memory_order_relaxed);
    totalUsage_.store(0, std::memory_order_relaxed);
    peakUsage_.store(0, std::memory_order_relaxed);
    lastTrimLevel_.store(0, std::memory_order_relaxed);
    callbacks_.clear();
}

} // namespace nova
