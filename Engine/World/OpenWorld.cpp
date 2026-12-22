#include "World/OpenWorld.h"
#include "Terrain/WorldTerrain.h"
#include <algorithm>
#include <cmath>

namespace nova {

namespace {
// Deterministic fast PRNG (Mulberry-style xorshift32) so world layout matches across all builds
struct FastRng {
    u32 state = 0xA37E1907u;
    u32 Next() noexcept {
        u32 x = state;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        state = x;
        return x;
    }
    f32 Float01() noexcept {
        return static_cast<f32>(Next() & 0x00FFFFFFu) / static_cast<f32>(0x01000000u);
    }
    f32 Range(f32 lo, f32 hi) noexcept { return lo + (hi - lo) * Float01(); }
};
} // namespace

bool RampSurface::SampleHeight(f32 x, f32 z, f32& outY, Vec3& outNormal) const noexcept {
    const f32 c = std::cos(yawRad);
    const f32 s = std::sin(yawRad);
    const f32 dx = x - center.x;
    const f32 dz = z - center.z;
    // Transform into ramp local space (+localZ = forward up ramp)
    const f32 lx = dx * c - dz * s;
    const f32 lz = dx * s + dz * c;
    if (std::fabs(lx) > halfWidth || std::fabs(lz) > halfLength) {
        return false;
    }
    const f32 t = Clamp((lz + halfLength) / (2.0f * halfLength), 0.0f, 1.0f);
    outY = baseY + t * topHeight;
    const f32 slope = topHeight / (2.0f * halfLength);
    // Normal tilted backward along local -Z
    const Vec3 localN = Vec3(0.0f, 1.0f, -slope).Normalized();
    outNormal = Vec3(localN.x * c + localN.z * s, localN.y, -localN.x * s + localN.z * c).Normalized();
    return true;
}

u8 OpenWorld::ChunkIndexAt(f32 x, f32 z) noexcept {
    const int cx = std::clamp(static_cast<int>((x + WorldTerrain::kWorldHalfSize) / kChunkSize), 0, 3);
    const int cz = std::clamp(static_cast<int>((z + WorldTerrain::kWorldHalfSize) / kChunkSize), 0, 3);
    return static_cast<u8>(cz * kChunksPerSide + cx);
}

void OpenWorld::Build() {
    chunks_.clear();
    props_.clear();
    colliders_.clear();
    ramps_.clear();
    relays_.clear();
    crystals_.clear();
    boostPads_.clear();

    chunks_.resize(kChunkCount);
    for (u32 cz = 0; cz < kChunksPerSide; ++cz) {
        for (u32 cx = 0; cx < kChunksPerSide; ++cx) {
            const u32 idx = cz * kChunksPerSide + cx;
            const f32 minX = -WorldTerrain::kWorldHalfSize + static_cast<f32>(cx) * kChunkSize;
            const f32 minZ = -WorldTerrain::kWorldHalfSize + static_cast<f32>(cz) * kChunkSize;
            chunks_[idx].cx = cx;
            chunks_[idx].cz = cz;
            chunks_[idx].bounds = {{minX, -15.0f, minZ}, {minX + kChunkSize, 65.0f, minZ + kChunkSize}};
        }
    }

    auto addProp = [&](WorldProp p, f32 colliderRadius = 0.0f) {
        p.chunkIdx = ChunkIndexAt(p.position.x, p.position.z);
        const u32 idx = static_cast<u32>(props_.size());
        props_.push_back(p);
        chunks_[p.chunkIdx].propIndices.push_back(idx);
        if (colliderRadius > 0.0f) {
            colliders_.push_back({{p.position.x, p.position.z}, colliderRadius, p.position.y + p.scale.y + 4.0f});
        }
    };

    // 1. Central Citadel skyline towers & solar arches flanking the plaza
    struct TowerDef { f32 x, z, w, h, d; Vec4 col; u8 tier; };
    const TowerDef towers[] = {
        {-20.0f, -22.0f, 6.5f, 24.0f, 6.5f, {0.42f, 0.50f, 0.58f, 1.0f}, 0},
        { 20.0f, -22.0f, 6.0f, 19.0f, 6.0f, {0.48f, 0.52f, 0.56f, 1.0f}, 0},
        {-22.0f,  21.0f, 6.2f, 15.0f, 5.8f, {0.38f, 0.45f, 0.52f, 1.0f}, 0},
        { 21.0f,  22.0f, 6.6f, 21.0f, 6.0f, {0.54f, 0.58f, 0.62f, 1.0f}, 0},
        {-38.0f, -18.0f, 5.8f, 14.0f, 5.5f, {0.50f, 0.48f, 0.46f, 1.0f}, 1},
        { 38.0f, -18.0f, 6.2f, 26.0f, 5.8f, {0.34f, 0.44f, 0.54f, 1.0f}, 1},
        {-38.0f,  18.0f, 5.6f, 12.5f, 5.8f, {0.44f, 0.48f, 0.52f, 1.0f}, 1},
        { 38.0f,  19.0f, 6.0f, 17.5f, 5.6f, {0.56f, 0.54f, 0.50f, 1.0f}, 1},
    };
    for (const auto& t : towers) {
        const f32 y = WorldTerrain::SampleHeight(t.x, t.z);
        addProp({PropKind::Building, {t.x, y + t.h * 0.5f - 0.3f, t.z}, {t.w, t.h, t.d},
                 0.0f, t.col, 0.35f, 0.48f, t.tier}, std::max(t.w, t.d) * 0.58f);
    }

    // 4 Solar Gateway arches at the plaza highway exits
    for (int i = 0; i < 4; ++i) {
        const f32 ang = static_cast<f32>(i) * kHalfPi;
        const f32 ax = std::sin(ang) * 32.0f;
        const f32 az = std::cos(ang) * 32.0f;
        const f32 ay = WorldTerrain::SampleHeight(ax, az);
        addProp({PropKind::SolarArch, {ax, ay, az}, {1.25f, 1.25f, 1.25f},
                 ang, {0.20f, 0.24f, 0.30f, 1.0f}, 0.72f, 0.30f, 0}, 0.0f);
    }

    // 2. Roadside streetlight pylons along Ring Highway
    for (int i = 0; i < 24; ++i) {
        const f32 ang = (static_cast<f32>(i) / 24.0f) * kTwoPi;
        const f32 lx = std::cos(ang) * (WorldTerrain::kRingRoadRadius + 6.4f);
        const f32 lz = std::sin(ang) * (WorldTerrain::kRingRoadRadius + 6.4f);
        const f32 ly = WorldTerrain::SampleHeight(lx, lz);
        if (ly > WorldTerrain::kWaterLevel + 0.3f) {
            addProp({PropKind::StreetLamp, {lx, ly + 2.8f, lz}, {0.32f, 5.6f, 0.32f},
                     -ang, {0.28f, 0.32f, 0.36f, 1.0f}, 0.75f, 0.35f, (i % 2 == 0) ? u8{0} : u8{1}}, 0.38f);
        }
    }

    // 3. Procedural Emerald Forest Pine Trees, Desert Rocks & Ancient Obelisks
    FastRng rng;
    for (int i = 0; i < 165; ++i) {
        const f32 x = rng.Range(-205.0f, 205.0f);
        const f32 z = rng.Range(-205.0f, 205.0f);
        const f32 r = std::sqrt(x * x + z * z);
        if (r < 40.0f || r > 205.0f) continue;
        if (WorldTerrain::IsOnRoadOrPlaza(x, z)) continue;
        if (std::fabs(r - WorldTerrain::kRingRoadRadius) < 10.5f) continue;

        const f32 h = WorldTerrain::SampleHeight(x, z);
        if (h < WorldTerrain::kWaterLevel + 1.4f || h > 22.0f) continue;

        const bool inDesert = (x > 52.0f && std::fabs(z) < 110.0f);
        const u8 tier = (i < 55) ? 0 : (i < 110 ? 1 : 2);
        if (inDesert) {
            if (rng.Float01() < 0.25f) {
                const f32 oh = rng.Range(7.5f, 16.0f);
                addProp({PropKind::Obelisk, {x, h + oh * 0.48f, z}, {1.8f, oh, 1.8f},
                         rng.Range(0, kTwoPi), {0.72f, 0.48f, 0.30f, 1.0f}, 0.15f, 0.80f, tier}, 1.3f);
            } else {
                const f32 rs = rng.Range(2.2f, 5.4f);
                addProp({PropKind::Rock, {x, h + rs * 0.35f, z}, {rs, rs * rng.Range(0.7f, 1.3f), rs * 0.9f},
                         rng.Range(0, kTwoPi), {0.62f, 0.44f, 0.31f, 1.0f}, 0.05f, 0.92f, tier}, rs * 0.68f);
            }
        } else {
            if (rng.Float01() < 0.18f) {
                const f32 rs = rng.Range(1.8f, 4.2f);
                addProp({PropKind::Rock, {x, h + rs * 0.32f, z}, {rs, rs * 0.85f, rs},
                         rng.Range(0, kTwoPi), {0.42f, 0.44f, 0.46f, 1.0f}, 0.05f, 0.88f, tier}, rs * 0.65f);
            } else {
                const f32 ts = rng.Range(0.95f, 1.75f);
                addProp({PropKind::PineTree, {x, h, z}, {ts, ts * rng.Range(0.95f, 1.35f), ts},
                         rng.Range(0, kTwoPi), {0.95f, 1.0f, 0.92f, 1.0f}, 0.02f, 0.86f, tier}, 0.72f * ts);
            }
        }
    }

    // 4. Stunt Jump Ramps along highways & scenic vistas
    auto addRamp = [&](f32 x, f32 z, f32 yaw, f32 topH = 3.8f) {
        const f32 y = WorldTerrain::SampleHeight(x, z);
        ramps_.push_back({{x, y, z}, yaw, 3.6f, 6.8f, y - 0.15f, topH});
    };
    addRamp(  0.0f, -60.0f, kPi, 3.5f);         // North spoke launch
    addRamp(  0.0f,  60.0f, 0.0f, 3.5f);        // South spoke launch
    addRamp( 92.0f,   0.0f, 0.0f, 3.8f);        // East highway jump
    addRamp(-92.0f,   0.0f, kPi, 3.8f);         // West highway jump
    addRamp(112.0f, -52.0f, Radians(215), 4.2f);// Desert mesa ramp
    addRamp(-62.0f,  95.0f, Radians(90), 4.0f); // Lagoon overlook jump

    // 5. Speed Boost Pads on highways & approaches
    auto addPad = [&](f32 x, f32 z, f32 yaw) {
        boostPads_.push_back({{x, WorldTerrain::SampleHeight(x, z) + 0.08f, z}, yaw, 4.4f});
    };
    addPad(  0.0f, -44.0f, kPi);
    addPad(  0.0f,  44.0f, 0.0f);
    addPad( 52.0f,   0.0f, kHalfPi);
    addPad(-52.0f,   0.0f, -kHalfPi);
    addPad( 92.0f,  26.0f, kPi);
    addPad( 92.0f, -26.0f, 0.0f);
    addPad(-92.0f,  26.0f, 0.0f);
    addPad(-92.0f, -26.0f, kPi);
    addPad( 34.0f,  86.0f, -kHalfPi);
    addPad(-34.0f, -86.0f, kHalfPi);

    // 6. 12 Ancient Solar Relays spanning every biome of Aethel-9
    struct RelaySeed { const char* name; f32 x, z; };
    const RelaySeed seeds[12] = {
        {"CITADEL GATE",     0.0f,  -20.0f},
        {"SOUTH BEACON",     0.0f,   92.0f},
        {"SUNRISE BEND",    92.0f,    0.0f},
        {"NORTH SUMMIT",     0.0f, -142.0f},
        {"WEST OVERLOOK",  -92.0f,    0.0f},
        {"MESA ARCH",      146.0f,  -38.0f},
        {"RED CANYON",     138.0f,   68.0f},
        {"EMERALD POND",   -56.0f,  -42.0f},
        {"CRYSTAL COVE",  -118.0f,   56.0f},
        {"PINE RIDGE",    -146.0f,  -72.0f},
        {"ALPINE PASS",     78.0f, -126.0f},
        {"HARBOR POINT",   -42.0f,  144.0f},
    };
    for (u32 i = 0; i < 12; ++i) {
        const f32 h = std::max(WorldTerrain::kWaterLevel + 0.25f,
                               WorldTerrain::SampleHeight(seeds[i].x, seeds[i].z));
        relays_.push_back({i, seeds[i].name, {seeds[i].x, h, seeds[i].z}, false, static_cast<f32>(i) * 0.55f});
    }

    // 7. 36 Collectible Solar Crystals along highway loop, spokes & scenic hills
    u32 cid = 0;
    // 16 around Ring Highway
    for (int i = 0; i < 16; ++i) {
        const f32 ang = (static_cast<f32>(i) / 16.0f) * kTwoPi + 0.19f;
        const f32 x = std::cos(ang) * WorldTerrain::kRingRoadRadius;
        const f32 z = std::sin(ang) * WorldTerrain::kRingRoadRadius;
        const f32 y = WorldTerrain::SampleHeight(x, z) + 1.5f;
        crystals_.push_back({cid++, {x, y, z}, false, static_cast<f32>(i) * 0.4f, ChunkIndexAt(x, z)});
    }
    // 8 along the 4 cardinal spokes
    for (int d = 0; d < 4; ++d) {
        const f32 ang = static_cast<f32>(d) * kHalfPi;
        for (f32 dist : {54.0f, 74.0f}) {
            const f32 x = std::sin(ang) * dist;
            const f32 z = std::cos(ang) * dist;
            const f32 y = WorldTerrain::SampleHeight(x, z) + 1.5f;
            crystals_.push_back({cid++, {x, y, z}, false, dist * 0.1f, ChunkIndexAt(x, z)});
        }
    }
    // 12 off-road exploration crystals near peaks, ruins, forest & lagoon
    const Vec2 explorePts[12] = {
        {130, 12}, {152, -74}, {112, 92}, {52, -135},
        {-28, -148}, {-112, -110}, {-148, -20}, {-135, 118},
        {-88, 128}, {46, 134}, {-14, 152}, {162, 26},
    };
    for (const auto& pt : explorePts) {
        const f32 y = std::max(WorldTerrain::kWaterLevel + 1.6f, WorldTerrain::SampleHeight(pt.x, pt.y) + 1.6f);
        crystals_.push_back({cid++, {pt.x, y, pt.y}, false, pt.x * 0.03f, ChunkIndexAt(pt.x, pt.y)});
    }
}

void OpenWorld::ResetCollectibles() noexcept {
    for (auto& r : relays_) r.activated = false;
    for (auto& c : crystals_) c.collected = false;
}

f32 OpenWorld::SampleSupportHeight(f32 x, f32 z, Vec3& outNormal, bool& outOnRamp) const noexcept {
    f32 bestY = WorldTerrain::SampleHeight(x, z);
    Vec3 bestN = WorldTerrain::SampleNormal(x, z);
    outOnRamp = false;

    for (const auto& ramp : ramps_) {
        f32 ry = 0.0f;
        Vec3 rn;
        if (ramp.SampleHeight(x, z, ry, rn) && ry > bestY) {
            bestY = ry;
            bestN = rn;
            outOnRamp = true;
        }
    }
    outNormal = bestN;
    return bestY;
}

void OpenWorld::ResolveHorizontalCollision(Vec3& pos, Vec3& vel, f32 entityRadius) const noexcept {
    // Keep rover within island playable perimeter (outer ocean rim)
    const f32 maxR = WorldTerrain::kWorldHalfSize - 24.0f;
    const f32 distSq = pos.x * pos.x + pos.z * pos.z;
    if (distSq > maxR * maxR) {
        const f32 dist = std::sqrt(distSq);
        const f32 nx = pos.x / dist;
        const f32 nz = pos.z / dist;
        pos.x = nx * maxR;
        pos.z = nz * maxR;
        const f32 vn = vel.x * nx + vel.z * nz;
        if (vn > 0.0f) {
            vel.x -= nx * vn * 1.25f;
            vel.z -= nz * vn * 1.25f;
        }
    }

    for (const auto& col : colliders_) {
        if (pos.y > col.maxHeight) continue;
        const f32 dx = pos.x - col.center.x;
        const f32 dz = pos.z - col.center.y;
        const f32 minDist = col.radius + entityRadius;
        const f32 d2 = dx * dx + dz * dz;
        if (d2 < minDist * minDist && d2 > 1e-6f) {
            const f32 d = std::sqrt(d2);
            const f32 nx = dx / d;
            const f32 nz = dz / d;
            pos.x = col.center.x + nx * minDist;
            pos.z = col.center.y + nz * minDist;
            const f32 vn = vel.x * nx + vel.z * nz;
            if (vn < 0.0f) {
                vel.x -= nx * vn * 1.15f;
                vel.z -= nz * vn * 1.15f;
                vel.x *= 0.85f;
                vel.z *= 0.85f;
            }
        }
    }
}

u32 OpenWorld::LitRelayCount() const noexcept {
    u32 n = 0;
    for (const auto& r : relays_) {
        if (r.activated) ++n;
    }
    return n;
}

u32 OpenWorld::CollectedCrystalCount() const noexcept {
    u32 n = 0;
    for (const auto& c : crystals_) {
        if (c.collected) ++n;
    }
    return n;
}

} // namespace nova
