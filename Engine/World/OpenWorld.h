#pragma once

#include "Core/Math.h"
#include "Core/Types.h"
#include <vector>

namespace nova {

enum class PropKind : u8 {
    Building = 0,
    PineTree,
    Rock,
    Obelisk,
    StreetLamp,
    SolarArch,
};

struct WorldProp {
    PropKind kind = PropKind::PineTree;
    Vec3 position{};
    Vec3 scale{1, 1, 1};
    f32 yawRad = 0.0f;
    Vec4 color{1, 1, 1, 1};
    f32 metallic = 0.1f;
    f32 roughness = 0.75f;
    u8 minQualityTier = 0;
    u8 chunkIdx = 0;
};

struct CircleCollider {
    Vec2 center{};
    f32 radius = 1.0f;
    f32 maxHeight = 10.0f;
};

struct RampSurface {
    Vec3 center{};
    f32 yawRad = 0.0f; // Forward launch direction
    f32 halfWidth = 3.2f;
    f32 halfLength = 6.5f;
    f32 baseY = 0.0f;
    f32 topHeight = 3.6f;

    [[nodiscard]] bool SampleHeight(f32 x, f32 z, f32& outY, Vec3& outNormal) const noexcept;
};

struct SolarRelay {
    u32 id = 0;
    const char* name = "";
    Vec3 position{};
    bool activated = false;
    f32 pulsePhase = 0.0f;
};

struct SolarCrystal {
    u32 id = 0;
    Vec3 position{};
    bool collected = false;
    f32 phase = 0.0f;
    u8 chunkIdx = 0;
};

struct BoostPad {
    Vec3 position{};
    f32 yawRad = 0.0f;
    f32 radius = 4.2f;
};

struct WorldChunk {
    u32 cx = 0;
    u32 cz = 0;
    AABB bounds{};
    std::vector<u32> propIndices;
};

// Seamless 4x4 partitioned open-world data store for Solaris Drift
class OpenWorld {
public:
    static constexpr u32 kChunksPerSide = 4;
    static constexpr u32 kChunkCount = kChunksPerSide * kChunksPerSide;
    static constexpr f32 kChunkSize = 128.0f;

    void Build();
    void ResetCollectibles() noexcept;

    [[nodiscard]] static u8 ChunkIndexAt(f32 x, f32 z) noexcept;
    [[nodiscard]] f32 SampleSupportHeight(f32 x, f32 z, Vec3& outNormal, bool& outOnRamp) const noexcept;
    void ResolveHorizontalCollision(Vec3& pos, Vec3& vel, f32 entityRadius) const noexcept;

    [[nodiscard]] const std::vector<WorldChunk>& Chunks() const noexcept { return chunks_; }
    [[nodiscard]] const std::vector<WorldProp>& Props() const noexcept { return props_; }
    [[nodiscard]] const std::vector<RampSurface>& Ramps() const noexcept { return ramps_; }
    [[nodiscard]] std::vector<SolarRelay>& Relays() noexcept { return relays_; }
    [[nodiscard]] const std::vector<SolarRelay>& Relays() const noexcept { return relays_; }
    [[nodiscard]] std::vector<SolarCrystal>& Crystals() noexcept { return crystals_; }
    [[nodiscard]] const std::vector<SolarCrystal>& Crystals() const noexcept { return crystals_; }
    [[nodiscard]] const std::vector<BoostPad>& BoostPads() const noexcept { return boostPads_; }

    [[nodiscard]] u32 LitRelayCount() const noexcept;
    [[nodiscard]] u32 CollectedCrystalCount() const noexcept;

private:
    std::vector<WorldChunk> chunks_;
    std::vector<WorldProp> props_;
    std::vector<CircleCollider> colliders_;
    std::vector<RampSurface> ramps_;
    std::vector<SolarRelay> relays_;
    std::vector<SolarCrystal> crystals_;
    std::vector<BoostPad> boostPads_;
};

} // namespace nova
