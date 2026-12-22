#pragma once

#include "Core/Math.h"
#include "Core/Types.h"
#include <vector>

namespace nova {

struct TrafficDrone {
    f32 orbitAngle = 0.0f;
    f32 radius = 92.0f;
    f32 angularSpeed = 0.22f;
    f32 laneOffset = 2.4f;
    Vec3 position{};
    f32 yawRad = 0.0f;
    f32 pitchRad = 0.0f;
    Vec4 color{0.9f, 0.4f, 0.1f, 1.0f};
    bool yielding = false;
};

struct SkyGlider {
    Vec2 center{};
    f32 radius = 45.0f;
    f32 altitude = 42.0f;
    f32 angle = 0.0f;
    f32 speed = 0.35f;
    Vec3 position{};
    f32 yawRad = 0.0f;
};

class TrafficSystem {
public:
    void Initialize();
    void Update(f32 dt, const Vec3& playerPos) noexcept;

    [[nodiscard]] const std::vector<TrafficDrone>& Drones() const noexcept { return drones_; }
    [[nodiscard]] const std::vector<SkyGlider>& Gliders() const noexcept { return gliders_; }

private:
    std::vector<TrafficDrone> drones_;
    std::vector<SkyGlider> gliders_;
};

} // namespace nova
