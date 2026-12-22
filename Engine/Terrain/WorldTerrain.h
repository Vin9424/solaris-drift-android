#pragma once

#include "Core/Math.h"
#include "Core/Types.h"

namespace nova {

enum class SurfaceType : u8 {
    Water = 0,
    Sand,
    Grass,
    Rock,
    Snow,
    Asphalt,
    Plaza,
};

// Shared analytical heightfield for the 512m x 512m open-world island "Aethel-9".
// Used identically by mesh generation, vehicle physics, AI patrol rovers, and prop placement.
class WorldTerrain {
public:
    static constexpr f32 kWorldSize = 512.0f;
    static constexpr f32 kWorldHalfSize = 256.0f;
    static constexpr f32 kWaterLevel = -1.6f;
    static constexpr f32 kRingRoadRadius = 92.0f;
    static constexpr f32 kRoadHalfWidth = 5.2f;
    static constexpr f32 kSpokeHalfWidth = 4.5f;
    static constexpr f32 kPlazaRadius = 30.0f;

    static f32 SampleHeight(f32 x, f32 z) noexcept;
    static Vec3 SampleNormal(f32 x, f32 z) noexcept;
    static SurfaceType SampleSurface(f32 x, f32 z) noexcept;
    static Vec4 SampleColor(f32 x, f32 z, f32 height) noexcept;

    // Signed distance-like helper: returns true when (x, z) is on a drivable paved road or plaza
    static bool IsOnRoadOrPlaza(f32 x, f32 z) noexcept;
    static bool IsInWater(f32 x, f32 z) noexcept;
};

} // namespace nova
