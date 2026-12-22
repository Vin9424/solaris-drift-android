#include "AI/TrafficSystem.h"
#include "Terrain/WorldTerrain.h"
#include <cmath>

namespace nova {

void TrafficSystem::Initialize() {
    drones_.clear();
    gliders_.clear();

    const Vec4 colors[6] = {
        {0.95f, 0.48f, 0.14f, 1.0f},
        {0.92f, 0.78f, 0.18f, 1.0f},
        {0.22f, 0.85f, 0.62f, 1.0f},
        {0.90f, 0.28f, 0.36f, 1.0f},
        {0.62f, 0.44f, 0.96f, 1.0f},
        {0.95f, 0.56f, 0.22f, 1.0f},
    };

    for (int i = 0; i < 6; ++i) {
        const bool clockwise = (i % 2 == 0);
        TrafficDrone d{};
        d.orbitAngle = (static_cast<f32>(i) / 6.0f) * kTwoPi;
        d.laneOffset = clockwise ? 2.5f : -2.5f;
        d.radius = WorldTerrain::kRingRoadRadius + d.laneOffset;
        d.angularSpeed = (clockwise ? 1.0f : -1.0f) * (0.14f + 0.025f * static_cast<f32>(i % 3));
        d.color = colors[i];
        drones_.push_back(d);
    }

    for (int i = 0; i < 8; ++i) {
        SkyGlider g{};
        g.center = {std::cos(i * 1.1f) * 75.0f, std::sin(i * 1.3f) * 68.0f};
        g.radius = 28.0f + static_cast<f32>(i % 4) * 14.0f;
        g.altitude = 36.0f + static_cast<f32>(i % 3) * 11.0f;
        g.angle = static_cast<f32>(i) * 0.78f;
        g.speed = (i % 2 == 0 ? 1.0f : -1.0f) * (0.28f + 0.05f * static_cast<f32>(i % 3));
        gliders_.push_back(g);
    }

    Update(0.0f, {999.0f, 0.0f, 999.0f});
}

void TrafficSystem::Update(f32 dt, const Vec3& playerPos) noexcept {
    for (auto& d : drones_) {
        const f32 x = std::cos(d.orbitAngle) * d.radius;
        const f32 z = std::sin(d.orbitAngle) * d.radius;
        const f32 dxp = playerPos.x - x;
        const f32 dzp = playerPos.z - z;
        const f32 distSq = dxp * dxp + dzp * dzp;

        // Simple collision-avoidance yield when the player rover pulls right in front
        d.yielding = distSq < 110.0f;
        const f32 speedMul = d.yielding ? 0.15f : 1.0f;
        d.orbitAngle += d.angularSpeed * speedMul * dt;

        const f32 nx = std::cos(d.orbitAngle) * d.radius;
        const f32 nz = std::sin(d.orbitAngle) * d.radius;
        const f32 ny = WorldTerrain::SampleHeight(nx, nz) + 0.85f;
        d.position = {nx, ny, nz};

        const f32 tx = -std::sin(d.orbitAngle) * (d.angularSpeed >= 0 ? 1.0f : -1.0f);
        const f32 tz =  std::cos(d.orbitAngle) * (d.angularSpeed >= 0 ? 1.0f : -1.0f);
        d.yawRad = std::atan2(tx, tz);
        const f32 aheadY = WorldTerrain::SampleHeight(nx + tx * 2.5f, nz + tz * 2.5f);
        d.pitchRad = std::atan2(ny - 0.85f - aheadY, 2.5f) * 0.5f;
    }

    for (auto& g : gliders_) {
        g.angle += g.speed * dt;
        const f32 x = g.center.x + std::cos(g.angle) * g.radius;
        const f32 z = g.center.y + std::sin(g.angle) * g.radius;
        const f32 y = g.altitude + std::sin(g.angle * 2.0f) * 2.8f;
        g.position = {x, y, z};
        const f32 tx = -std::sin(g.angle) * (g.speed >= 0 ? 1.0f : -1.0f);
        const f32 tz =  std::cos(g.angle) * (g.speed >= 0 ? 1.0f : -1.0f);
        g.yawRad = std::atan2(tx, tz);
    }
}

} // namespace nova
