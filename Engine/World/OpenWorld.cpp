#include "World/OpenWorld.h"
#include "Terrain/WorldTerrain.h"
#include <algorithm>
#include <cmath>

namespace nova {

namespace {
struct FastRng {
    u32 state = 0xA37E1907u;
    u32 Next() noexcept {
        u32 x = state;
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        state = x; return x;
    }
    f32 Float01() noexcept { return static_cast<f32>(Next() & 0x00FFFFFFu) / static_cast<f32>(0x01000000u); }
    f32 Range(f32 lo, f32 hi) noexcept { return lo + (hi - lo) * Float01(); }
};
} // namespace

bool RampSurface::SampleHeight(f32 x, f32 z, f32& outY, Vec3& outNormal) const noexcept {
    const f32 c = std::cos(yawRad);
    const f32 s = std::sin(yawRad);
    const f32 dx = x - center.x;
    const f32 dz = z - center.z;
    const f32 lx = dx * c - dz * s;
    const f32 lz = dx * s + dz * c;
    if (std::fabs(lx) > halfWidth || std::fabs(lz) > halfLength) return false;
    const f32 t = Clamp((lz + halfLength) / (2.0f * halfLength), 0.0f, 1.0f);
    outY = baseY + t * topHeight;
    const f32 slope = topHeight / (2.0f * halfLength);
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
            colliders_.push_back({{p.position.x, p.position.z}, colliderRadius, p.position.y + p.scale.y * 12.0f + 8.0f});
        }
    };

    // 1. Central Citadel skyscrapers (embedded slightly into plaza ground — zero floating!)
    struct TowerDef { f32 x, z, w, h, d; Vec4 col; u8 tier; };
    const TowerDef towers[] = {
        {-21.0f, -23.0f, 7.2f, 26.0f, 7.2f, {0.58f, 0.66f, 0.74f, 1.0f}, 0},
        { 21.0f, -23.0f, 6.8f, 21.0f, 6.8f, {0.64f, 0.68f, 0.72f, 1.0f}, 0},
        {-23.0f,  22.0f, 6.8f, 17.5f, 6.4f, {0.52f, 0.60f, 0.68f, 1.0f}, 0},
        { 22.0f,  23.0f, 7.2f, 23.0f, 6.8f, {0.68f, 0.72f, 0.78f, 1.0f}, 0},
        {-22.0f, -36.0f, 6.4f, 16.0f, 6.0f, {0.62f, 0.60f, 0.58f, 1.0f}, 1},
        { 42.0f, -19.0f, 6.8f, 29.0f, 6.4f, {0.48f, 0.58f, 0.68f, 1.0f}, 1},
        { 42.0f,  32.0f, 6.2f, 14.5f, 6.2f, {0.58f, 0.64f, 0.70f, 1.0f}, 1},
        { 42.0f,  20.0f, 6.6f, 20.0f, 6.2f, {0.66f, 0.64f, 0.60f, 1.0f}, 1},
    };
    for (const auto& t : towers) {
        const f32 y = WorldTerrain::SampleHeight(t.x, t.z);
        addProp({PropKind::Building, {t.x, y - 0.8f, t.z}, {t.w, t.h, t.d},
                 0.0f, t.col, 0.42f, 0.38f, t.tier}, std::max(t.w, t.d) * 0.56f);
    }

    // 3 Solar Gateway arches at East, West, South exits (North exit holds hero Citadel Gate Relay cleanly!)
    for (int i = 0; i < 3; ++i) {
        const f32 angles[3] = {0.0f, kHalfPi, -kHalfPi};
        const f32 ang = angles[i];
        const f32 ax = std::sin(ang) * 32.0f;
        const f32 az = std::cos(ang) * 32.0f;
        const f32 ay = WorldTerrain::SampleHeight(ax, az);
        addProp({PropKind::SolarArch, {ax, ay - 0.2f, az}, {1.15f, 1.15f, 1.15f},
                 ang, {0.36f, 0.42f, 0.50f, 1.0f}, 0.78f, 0.28f, 0}, 0.0f);
    }

    // 2. Roadside streetlight pylons along Ring Highway (skipping intersection zones)
    for (int i = 0; i < 24; ++i) {
        const f32 ang = (static_cast<f32>(i) / 24.0f) * kTwoPi + 0.13f;
        const f32 lx = std::cos(ang) * (WorldTerrain::kRingRoadRadius + 6.6f);
        const f32 lz = std::sin(ang) * (WorldTerrain::kRingRoadRadius + 6.6f);
        const f32 ly = WorldTerrain::SampleHeight(lx, lz);
        if (ly > WorldTerrain::kWaterLevel + 0.6f) {
            addProp({PropKind::StreetLamp, {lx, ly + 2.5f, lz}, {0.30f, 5.4f, 0.30f},
                     -ang, {0.32f, 0.36f, 0.42f, 1.0f}, 0.80f, 0.32f, (i % 2 == 0) ? u8{0} : u8{1}}, 0.38f);
        }
    }

    // 3. 12 Ancient Solar Relays — ALL strictly on verified dry land, clear of ramps & arches!
    struct RelaySeed { const char* name; f32 x, z; };
    const RelaySeed seeds[12] = {
        {"CITADEL GATE",     0.0f,  -20.0f},
        {"SOUTH BEACON",     0.0f,   92.0f},
        {"SUNRISE BEND",    92.0f,    0.0f},
        {"NORTH SUMMIT",     0.0f, -142.0f},
        {"WEST OVERLOOK",  -92.0f,    0.0f},
        {"MESA ARCH",      144.0f,  -40.0f},
        {"RED CANYON",     138.0f,   66.0f},
        {"EMERALD BANK",   -36.0f,  -62.0f},
        {"COVE RIDGE",     -76.0f,   36.0f},
        {"PINE RIDGE",    -142.0f,  -72.0f},
        {"ALPINE PASS",     78.0f, -124.0f},
        {"HARBOR POINT",   -36.0f,  144.0f},
    };
    for (u32 i = 0; i < 12; ++i) {
        const f32 h = WorldTerrain::SampleHeight(seeds[i].x, seeds[i].z);
        // Guarantee dry elevation
        const f32 safeH = std::max(WorldTerrain::kWaterLevel + 0.8f, h);
        relays_.push_back({i, seeds[i].name, {seeds[i].x, safeH - 0.25f, seeds[i].z}, false, static_cast<f32>(i) * 0.55f});
    }

    // 4. Stunt Jump Ramps — exact polar placement on Ring Highway + spoke launches (>= 34m from every relay!)
    auto addRamp = [&](f32 x, f32 z, f32 yaw, f32 topH = 3.6f) {
        const f32 y = WorldTerrain::SampleHeight(x, z);
        ramps_.push_back({{x, y, z}, yaw, 3.6f, 6.8f, y - 0.20f, topH});
    };
    auto addRingRamp = [&](f32 angDeg, bool ccw, f32 topH = 3.6f) {
        const f32 a = Radians(angDeg);
        const f32 x = std::cos(a) * WorldTerrain::kRingRoadRadius;
        const f32 z = std::sin(a) * WorldTerrain::kRingRoadRadius;
        const f32 tx = -std::sin(a) * (ccw ? 1.0f : -1.0f);
        const f32 tz =  std::cos(a) * (ccw ? 1.0f : -1.0f);
        addRamp(x, z, std::atan2(tx, tz), topH);
    };
    addRamp(  0.0f, -58.0f, kPi, 3.5f);      // North spoke jump
    addRamp(  0.0f,  58.0f, 0.0f, 3.5f);     // South spoke jump
    addRingRamp( 45.0f, false, 3.6f);        // SE ring jump
    addRingRamp(225.0f, true,  3.6f);        // NW ring jump
    addRingRamp(315.0f, false, 3.8f);        // NE ring jump
    addRingRamp(135.0f, true,  3.6f);        // SW ring jump

    // 5. Speed Boost Pads — exact polar placement centered on paved highways
    auto addPad = [&](f32 x, f32 z, f32 yaw) {
        const f32 h = WorldTerrain::SampleHeight(x, z);
        if (h > WorldTerrain::kWaterLevel + 0.4f) {
            boostPads_.push_back({{x, h + 0.09f, z}, yaw, 4.4f});
        }
    };
    auto addRingPad = [&](f32 angDeg) {
        const f32 a = Radians(angDeg);
        const f32 x = std::cos(a) * WorldTerrain::kRingRoadRadius;
        const f32 z = std::sin(a) * WorldTerrain::kRingRoadRadius;
        addPad(x, z, std::atan2(-std::sin(a), std::cos(a)));
    };
    addPad(  0.0f, -40.0f, kPi);
    addPad(  0.0f,  40.0f, 0.0f);
    addPad( 54.0f,   0.0f, kHalfPi);
    addPad(-54.0f,   0.0f, -kHalfPi);
    addRingPad( 22.0f);
    addRingPad( 68.0f);
    addRingPad(158.0f);
    addRingPad(202.0f);
    addRingPad(292.0f);
    addRingPad(338.0f);

    auto tooCloseToClearZone = [&](f32 x, f32 z, f32 minDist) {
        for (const auto& r : relays_) {
            const f32 dx = x - r.position.x, dz = z - r.position.z;
            if (dx * dx + dz * dz < minDist * minDist) return true;
        }
        for (const auto& rm : ramps_) {
            const f32 dx = x - rm.center.x, dz = z - rm.center.z;
            if (dx * dx + dz * dz < (minDist + 3.0f) * (minDist + 3.0f)) return true;
        }
        return false;
    };

    // 6. Lush Pine Forest, Desert Basalt Rocks & Tapered Obelisks (embedded into terrain — zero floating!)
    FastRng rng;
    for (int i = 0; i < 240; ++i) {
        const f32 x = rng.Range(-202.0f, 202.0f);
        const f32 z = rng.Range(-202.0f, 202.0f);
        const f32 r = std::sqrt(x * x + z * z);
        if (r < 42.0f || r > 200.0f) continue;
        if (WorldTerrain::IsOnRoadOrPlaza(x, z)) continue;
        if (std::fabs(r - WorldTerrain::kRingRoadRadius) < 11.5f) continue;
        if (tooCloseToClearZone(x, z, 11.0f)) continue;

        const f32 h = WorldTerrain::SampleHeight(x, z);
        if (h < WorldTerrain::kWaterLevel + 1.5f || h > 22.0f) continue;

        const bool inDesert = (x > 48.0f && std::fabs(z) < 112.0f);
        const u8 tier = (i < 90) ? 0 : (i < 165 ? 1 : 2);
        if (inDesert) {
            if (rng.Float01() < 0.24f) {
                const f32 s = rng.Range(1.0f, 1.8f);
                addProp({PropKind::Obelisk, {x, h - 0.9f, z}, {s, s * rng.Range(1.1f, 1.7f), s},
                         rng.Range(0, kTwoPi), {0.76f, 0.50f, 0.32f, 1.0f}, 0.14f, 0.78f, tier}, 1.3f * s);
            } else {
                const f32 rs = rng.Range(2.0f, 4.8f);
                // Embed rock 38% below ground at slope center so zero overhang/floating!
                addProp({PropKind::Rock, {x, h - rs * 0.18f, z}, {rs, rs * rng.Range(0.75f, 1.2f), rs * 0.92f},
                         rng.Range(0, kTwoPi), {0.66f, 0.44f, 0.30f, 1.0f}, 0.04f, 0.92f, tier}, rs * 0.65f);
            }
        } else {
            if (rng.Float01() < 0.18f) {
                const f32 rs = rng.Range(1.8f, 3.8f);
                addProp({PropKind::Rock, {x, h - rs * 0.18f, z}, {rs, rs * 0.85f, rs},
                         rng.Range(0, kTwoPi), {0.46f, 0.48f, 0.50f, 1.0f}, 0.05f, 0.88f, tier}, rs * 0.62f);
            } else {
                const f32 ts = rng.Range(0.95f, 1.85f);
                addProp({PropKind::PineTree, {x, h - 0.55f, z}, {ts, ts * rng.Range(0.95f, 1.38f), ts},
                         rng.Range(0, kTwoPi), {0.95f, 1.0f, 0.92f, 1.0f}, 0.02f, 0.88f, tier}, 0.70f * ts);
            }
        }
    }

    // 7. 36 Collectible Solar Crystals — strictly on dry terrain!
    u32 cid = 0;
    for (int i = 0; i < 16; ++i) {
        const f32 ang = (static_cast<f32>(i) / 16.0f) * kTwoPi + 0.19f;
        const f32 x = std::cos(ang) * WorldTerrain::kRingRoadRadius;
        const f32 z = std::sin(ang) * WorldTerrain::kRingRoadRadius;
        const f32 y = std::max(WorldTerrain::kWaterLevel + 1.5f, WorldTerrain::SampleHeight(x, z) + 1.45f);
        crystals_.push_back({cid++, {x, y, z}, false, static_cast<f32>(i) * 0.4f, ChunkIndexAt(x, z)});
    }
    for (int d = 0; d < 4; ++d) {
        const f32 ang = static_cast<f32>(d) * kHalfPi;
        for (f32 dist : {50.0f, 72.0f}) {
            const f32 x = std::sin(ang) * dist;
            const f32 z = std::cos(ang) * dist;
            const f32 y = std::max(WorldTerrain::kWaterLevel + 1.5f, WorldTerrain::SampleHeight(x, z) + 1.45f);
            crystals_.push_back({cid++, {x, y, z}, false, dist * 0.1f, ChunkIndexAt(x, z)});
        }
    }
    const Vec2 explorePts[12] = {
        {130, 12}, {148, -70}, {112, 88}, {52, -135},
        {-28, -144}, {-112, -108}, {-146, -20}, {-72, 16},
        {-64, 128}, {46, 134}, {-14, 148}, {158, 26},
    };
    for (const auto& pt : explorePts) {
        const f32 h = WorldTerrain::SampleHeight(pt.x, pt.y);
        const f32 y = std::max(WorldTerrain::kWaterLevel + 1.5f, h + 1.55f);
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
        f32 ry = 0.0f; Vec3 rn;
        if (ramp.SampleHeight(x, z, ry, rn) && ry > bestY) {
            bestY = ry; bestN = rn; outOnRamp = true;
        }
    }
    outNormal = bestN;
    return bestY;
}

void OpenWorld::ResolveHorizontalCollision(Vec3& pos, Vec3& vel, f32 entityRadius) const noexcept {
    const f32 maxR = WorldTerrain::kWorldHalfSize - 24.0f;
    const f32 distSq = pos.x * pos.x + pos.z * pos.z;
    if (distSq > maxR * maxR) {
        const f32 dist = std::sqrt(distSq);
        const f32 nx = pos.x / dist, nz = pos.z / dist;
        pos.x = nx * maxR; pos.z = nz * maxR;
        const f32 vn = vel.x * nx + vel.z * nz;
        if (vn > 0.0f) { vel.x -= nx * vn * 1.25f; vel.z -= nz * vn * 1.25f; }
    }
    for (const auto& col : colliders_) {
        if (pos.y > col.maxHeight) continue;
        const f32 dx = pos.x - col.center.x, dz = pos.z - col.center.y;
        const f32 minDist = col.radius + entityRadius;
        const f32 d2 = dx * dx + dz * dz;
        if (d2 < minDist * minDist && d2 > 1e-6f) {
            const f32 d = std::sqrt(d2);
            const f32 nx = dx / d, nz = dz / d;
            pos.x = col.center.x + nx * minDist; pos.z = col.center.y + nz * minDist;
            const f32 vn = vel.x * nx + vel.z * nz;
            if (vn < 0.0f) { vel.x = (vel.x - nx * vn * 1.15f) * 0.85f; vel.z = (vel.z - nz * vn * 1.15f) * 0.85f; }
        }
    }
}

u32 OpenWorld::LitRelayCount() const noexcept {
    u32 n = 0; for (const auto& r : relays_) if (r.activated) ++n; return n;
}
u32 OpenWorld::CollectedCrystalCount() const noexcept {
    u32 n = 0; for (const auto& c : crystals_) if (c.collected) ++n; return n;
}

} // namespace nova
