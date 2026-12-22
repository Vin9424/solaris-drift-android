#include "Terrain/WorldTerrain.h"
#include <algorithm>
#include <cmath>

namespace nova {

namespace {

f32 SmoothStep(f32 edge0, f32 edge1, f32 x) noexcept {
    const f32 t = Clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

f32 RingRoadDist(f32 r) noexcept {
    return std::fabs(r - WorldTerrain::kRingRoadRadius);
}

f32 SpokeDist(f32 x, f32 z) noexcept {
    const f32 r = std::sqrt(x * x + z * z);
    if (r > 135.0f) return 999.0f;
    return std::min(std::fabs(x), std::fabs(z));
}

} // namespace

f32 WorldTerrain::SampleHeight(f32 x, f32 z) noexcept {
    const f32 r = std::sqrt(x * x + z * z);

    // Base rolling island topography across distinct biome quadrants
    const f32 wave1 = std::sin(x * 0.022f + 0.4f) * std::cos(z * 0.019f - 0.2f) * 8.5f;
    const f32 wave2 = std::sin(x * 0.055f - z * 0.042f) * 2.8f;
    const f32 wave3 = std::cos(x * 0.095f + z * 0.088f) * 0.9f;
    f32 h = 1.6f + wave1 + wave2 + wave3;

    // North alpine ridge / scenic peaks
    const f32 northFactor = SmoothStep(-40.0f, -150.0f, z) * SmoothStep(210.0f, 115.0f, std::fabs(x));
    h += northFactor * (22.0f + 7.5f * std::sin(x * 0.05f) * std::cos(z * 0.04f));

    // East desert terraced mesa plateau
    const f32 eastFactor = SmoothStep(55.0f, 145.0f, x) * SmoothStep(150.0f, 20.0f, std::fabs(z));
    const f32 mesaRaw = std::sin(x * 0.032f) * std::cos(z * 0.038f);
    h += eastFactor * (SmoothStep(0.15f, 0.45f, mesaRaw) * 14.0f + 2.5f);

    // South-west crystal lagoon & sheltered cove bay
    const f32 dxCove = x + 108.0f;
    const f32 dzCove = z - 96.0f;
    const f32 coveDist = std::sqrt(dxCove * dxCove + dzCove * dzCove);
    const f32 coveCarve = 1.0f - SmoothStep(28.0f, 76.0f, coveDist);
    h -= coveCarve * 9.5f;

    // Small scenic central lake pond on west-north side inside forest (clear of Citadel towers)
    const f32 dxPond = x + 68.0f;
    const f32 dzPond = z + 54.0f;
    const f32 pondDist = std::sqrt(dxPond * dxPond + dzPond * dzPond);
    h -= (1.0f - SmoothStep(11.0f, 25.0f, pondDist)) * 5.2f;

    // Outer coastline drop into the ocean ring
    const f32 coastDrop = SmoothStep(168.0f, 238.0f, r);
    h = Lerp(h, -9.0f, coastDrop);

    // Flatten central citadel plaza cleanly at y = 0.2
    const f32 plazaBlend = 1.0f - SmoothStep(kPlazaRadius - 2.0f, kPlazaRadius + 16.0f, r);
    h = Lerp(h, 0.2f, plazaBlend);

    // Flatten Ring Highway cleanly at y = 1.1 (elevated causeway across cove edge!)
    const f32 rd = RingRoadDist(r);
    const f32 ringBlend = 1.0f - SmoothStep(kRoadHalfWidth + 1.0f, kRoadHalfWidth + 10.0f, rd);
    const f32 ringTargetY = 1.1f + std::max(0.0f, SmoothStep(-55.0f, -110.0f, z) * 2.8f);
    h = Lerp(h, ringTargetY, ringBlend);

    // Flatten 4 cardinal spoke roads connecting Plaza to Ring Highway
    if (r > kPlazaRadius - 4.0f && r < kRingRoadRadius + 38.0f) {
        const f32 sd = SpokeDist(x, z);
        const f32 spokeBlend = 1.0f - SmoothStep(kSpokeHalfWidth + 0.8f, kSpokeHalfWidth + 8.5f, sd);
        const f32 t = Clamp((r - kPlazaRadius) / (kRingRoadRadius - kPlazaRadius), 0.0f, 1.0f);
        const f32 spokeTargetY = Lerp(0.2f, ringTargetY, t);
        h = Lerp(h, spokeTargetY, spokeBlend * (1.0f - SmoothStep(kRingRoadRadius + 18.0f, kRingRoadRadius + 38.0f, r)));
    }

    return h;
}

Vec3 WorldTerrain::SampleNormal(f32 x, f32 z) noexcept {
    constexpr f32 e = 0.65f;
    const f32 hL = SampleHeight(x - e, z);
    const f32 hR = SampleHeight(x + e, z);
    const f32 hD = SampleHeight(x, z - e);
    const f32 hU = SampleHeight(x, z + e);
    return Vec3(hL - hR, 2.0f * e, hD - hU).Normalized();
}

bool WorldTerrain::IsOnRoadOrPlaza(f32 x, f32 z) noexcept {
    const f32 r = std::sqrt(x * x + z * z);
    if (r <= kPlazaRadius + 1.5f) return true;
    if (RingRoadDist(r) <= kRoadHalfWidth + 0.8f) return true;
    if (r <= kRingRoadRadius + 24.0f && SpokeDist(x, z) <= kSpokeHalfWidth + 0.6f) return true;
    return false;
}

bool WorldTerrain::IsInWater(f32 x, f32 z) noexcept {
    return SampleHeight(x, z) < kWaterLevel - 0.05f;
}

SurfaceType WorldTerrain::SampleSurface(f32 x, f32 z) noexcept {
    const f32 r = std::sqrt(x * x + z * z);
    if (r <= kPlazaRadius) return SurfaceType::Plaza;
    if (RingRoadDist(r) <= kRoadHalfWidth || (r <= kRingRoadRadius + 22.0f && SpokeDist(x, z) <= kSpokeHalfWidth)) {
        return SurfaceType::Asphalt;
    }
    const f32 h = SampleHeight(x, z);
    if (h < kWaterLevel) return SurfaceType::Water;
    if (h < kWaterLevel + 2.1f) return SurfaceType::Sand;
    if (h > 19.5f) return SurfaceType::Snow;
    if (h > 11.2f || x > 70.0f) return SurfaceType::Rock;
    return SurfaceType::Grass;
}

Vec4 WorldTerrain::SampleColor(f32 x, f32 z, f32 h) noexcept {
    const f32 r = std::sqrt(x * x + z * z);

    // Central Citadel plaza with illuminated cyan radial ring & subtle concrete grid
    if (r <= kPlazaRadius) {
        if ((r > 13.8f && r < 15.2f) || (r > 27.6f && r < 29.2f)) {
            return {0.16f, 0.72f, 0.92f, 1.0f};
        }
        const bool tile = (static_cast<int>(std::floor(x * 0.25f)) + static_cast<int>(std::floor(z * 0.25f))) % 2 == 0;
        return tile ? Vec4{0.34f, 0.37f, 0.41f, 1.0f} : Vec4{0.28f, 0.31f, 0.35f, 1.0f};
    }

    // Ring Highway asphalt + golden dashed lane markings + crisp shoulders
    const f32 rd = RingRoadDist(r);
    if (rd <= kRoadHalfWidth + 0.6f) {
        if (rd > kRoadHalfWidth - 0.5f) return {0.72f, 0.74f, 0.76f, 1.0f};
        const f32 ang = std::atan2(z, x);
        if (rd < 0.38f && std::sin(ang * 48.0f) > 0.15f) {
            return {0.95f, 0.76f, 0.20f, 1.0f};
        }
        return {0.14f, 0.15f, 0.18f, 1.0f};
    }

    // Cardinal highway spokes
    if (r <= kRingRoadRadius + 24.0f) {
        const f32 sd = SpokeDist(x, z);
        if (sd <= kSpokeHalfWidth + 0.5f) {
            if (sd > kSpokeHalfWidth - 0.45f) return {0.68f, 0.70f, 0.72f, 1.0f};
            const f32 along = (std::fabs(x) < std::fabs(z)) ? std::fabs(z) : std::fabs(x);
            if (sd < 0.32f && std::fmod(along, 8.0f) < 4.2f) {
                return {0.95f, 0.76f, 0.20f, 1.0f};
            }
            return {0.15f, 0.16f, 0.19f, 1.0f};
        }
    }

    // Seabed & coastal golden sand beach
    if (h < kWaterLevel - 1.2f) return {0.11f, 0.24f, 0.30f, 1.0f};
    if (h < kWaterLevel + 2.0f) return {0.78f, 0.70f, 0.48f, 1.0f};

    // High alpine snow peaks
    if (h > 19.0f) return {0.84f, 0.88f, 0.94f, 1.0f};

    // East desert terracotta canyon / sandstone rock biome
    const f32 desertBlend = SmoothStep(28.0f, 82.0f, x) * SmoothStep(155.0f, 40.0f, std::fabs(z));
    const f32 rockBlend = SmoothStep(9.0f, 14.5f, h);

    const f32 patch = 0.5f + 0.5f * std::sin(x * 0.11f) * std::cos(z * 0.09f);
    const Vec3 grass(Lerp(0.15f, 0.26f, patch), Lerp(0.36f, 0.50f, patch), Lerp(0.14f, 0.20f, patch));
    const Vec3 desert(Lerp(0.68f, 0.78f, patch), Lerp(0.45f, 0.54f, patch), Lerp(0.28f, 0.32f, patch));
    const Vec3 rock(0.42f, 0.39f, 0.37f);

    Vec3 col = Vec3::Lerp(grass, desert, desertBlend);
    col = Vec3::Lerp(col, rock, rockBlend * (1.0f - desertBlend * 0.5f));
    return {col.x, col.y, col.z, 1.0f};
}

} // namespace nova
