#include "AI/TrafficSystem.h"
#include "Audio/AudioEngine.h"
#include "Core/ECS.h"
#include "Core/Math.h"
#include "Core/Memory.h"
#include "Game/SolarisGame.h"
#include "Graphics/Camera.h"
#include "Graphics/Mesh.h"
#include "Graphics/QualityPresets.h"
#include "Platform/Input.h"
#include "Profiling/Profiler.h"
#include "Renderer/HudOverlay.h"
#include "Terrain/WorldTerrain.h"
#include "Vehicles/RoverVehicle.h"
#include "Weather/WeatherSystem.h"
#include "World/OpenWorld.h"

#include <cmath>
#include <iostream>

using namespace nova;

namespace {

int gTestsPassed = 0;
int gTestsFailed = 0;

void Expect(bool cond, const char* expr, int line) {
    if (cond) ++gTestsPassed;
    else { ++gTestsFailed; std::cerr << "[FAIL] line " << line << ": " << expr << "\n"; }
}
#define EXPECT(expr) Expect((expr), #expr, __LINE__)
bool Approx(f32 a, f32 b, f32 eps = 1e-4f) { return std::fabs(a - b) <= eps; }

void TestCoreMathMemoryECS() {
    const Vec3 c = Vec3::Cross({1, 0, 0}, {0, 1, 0});
    EXPECT(Approx(c.z, 1.0f));
    const Mat4 view = Mat4::LookAt({0, 5, 15}, {0, 0, 0}, Vec3::Up());
    const Mat4 proj = Mat4::PerspectiveVulkan(Radians(60.0f), 16.0f / 9.0f, 0.5f, 200.0f, true);
    EXPECT(proj.At(1, 1) < 0.0f);
    const Frustum fr = Frustum::FromViewProjVulkan(proj * view);
    EXPECT(fr.IntersectsAABB({{-1, -1, -1}, {1, 1, 1}}));
    EXPECT(!fr.IntersectsAABB({{-1, -1, 40}, {1, 1, 42}}));

    auto& tracker = MemoryTracker::Instance();
    tracker.ResetForTests();
    {
        ArenaAllocator arena(1024);
        EXPECT(arena.Allocate(10, 16) != nullptr);
        EXPECT(arena.Allocate(2048, 16) == nullptr);
    }
    EXPECT(tracker.CategoryUsage(MemoryCategory::General) == 0);

    Registry reg;
    EntityId e = reg.CreateEntity("Tower");
    reg.Add(e, TransformComponent{{1, 2, 3}, Quat::Identity(), {1, 1, 1}});
    EXPECT(reg.EntityCount() == 1);
    reg.DestroyEntity(e);
    EXPECT(reg.EntityCount() == 0);
}

void TestWorldTerrainAndChunks() {
    // Plaza must be flat at y=0.2, lagoon carved underwater, north peaks elevated
    EXPECT(Approx(WorldTerrain::SampleHeight(0, 0), 0.2f, 0.05f));
    EXPECT(WorldTerrain::SampleSurface(0, 0) == SurfaceType::Plaza);
    EXPECT(WorldTerrain::SampleSurface(WorldTerrain::kRingRoadRadius, 0) == SurfaceType::Asphalt);
    EXPECT(WorldTerrain::IsInWater(-108.0f, 96.0f));
    EXPECT(WorldTerrain::SampleHeight(0.0f, -155.0f) > 15.0f);

    OpenWorld world;
    world.Build();
    EXPECT(world.Chunks().size() == 16);
    EXPECT(world.Relays().size() == 12);
    EXPECT(world.Crystals().size() == 36);
    EXPECT(world.Ramps().size() >= 6);
    EXPECT(world.BoostPads().size() >= 8);
    EXPECT(!world.Props().empty());

    // Verify NO relay is underwater & NO ramp overlaps any relay
    for (const auto& rel : world.Relays()) {
        EXPECT(rel.position.y >= WorldTerrain::kWaterLevel + 0.3f);
        for (const auto& rm : world.Ramps()) {
            const f32 dx = rel.position.x - rm.center.x;
            const f32 dz = rel.position.z - rm.center.z;
            EXPECT(std::sqrt(dx * dx + dz * dz) >= 24.0f);
        }
    }
    // Verify ALL boost pads sit on paved highway/plaza
    for (const auto& pad : world.BoostPads()) {
        EXPECT(WorldTerrain::IsOnRoadOrPlaza(pad.position.x, pad.position.z));
    }
    // Verify NO skyscraper building stands in water
    for (const auto& prop : world.Props()) {
        if (prop.kind == PropKind::Building) {
            EXPECT(WorldTerrain::SampleHeight(prop.position.x, prop.position.z) > WorldTerrain::kWaterLevel + 0.1f);
        }
    }

    // Verify ramp height interpolation lifts above flat ground
    const auto& ramp = world.Ramps()[0];
    f32 ry = 0.0f; Vec3 rn;
    EXPECT(ramp.SampleHeight(ramp.center.x, ramp.center.z, ry, rn));
    EXPECT(ry > ramp.baseY + 0.5f && rn.y > 0.5f);
}

void TestRoverPhysicsTrafficWeatherAudio() {
    OpenWorld world;
    world.Build();

    RoverVehicle rover;
    const f32 sy = WorldTerrain::SampleHeight(0, 8) + RoverVehicle::kWheelRadius + 0.35f;
    rover.Reset({0, sy, 8}, kPi);
    DriveInput gas{}; gas.throttle = 1.0f;
    for (int i = 0; i < 60; ++i) rover.Update(gas, world, 1.0f / 60.0f);
    EXPECT(rover.SpeedMs() > 12.0f);
    EXPECT(rover.Position().z < 4.0f); // Facing north (-Z)

    // Test turbo boost accelerates faster and consumes boost charge
    const f32 preBoost = rover.BoostCharge();
    DriveInput boost{}; boost.throttle = 1.0f; boost.boost = true;
    for (int i = 0; i < 30; ++i) rover.Update(boost, world, 1.0f / 60.0f);
    EXPECT(rover.BoostCharge() < preBoost);
    EXPECT(rover.SpeedKmh() > 75.0f);

    // AI traffic patrol drones & gliders
    TrafficSystem traffic;
    traffic.Initialize();
    EXPECT(traffic.Drones().size() == 6);
    EXPECT(traffic.Gliders().size() == 8);
    const Vec3 before = traffic.Drones()[0].position;
    traffic.Update(0.5f, {0, 0, 0});
    EXPECT((traffic.Drones()[0].position - before).Length() > 0.5f);

    // Weather transitions
    WeatherSystem weather;
    weather.SetMode(WeatherMode::Storm);
    for (int i = 0; i < 60; ++i) weather.Update(0.05f, i * 0.05f, 0.5f);
    EXPECT(weather.State().rainIntensity > 0.8f);

    // Procedural AAudio DSP synth produces real non-zero waveform + respects mute
    AudioEngine audio;
    audio.UpdateVehicleState(0.6f, 0.2f, true, false, 0.3f);
    audio.TriggerRelayActivated();
    f32 buf[128]{};
    audio.RenderSamples(buf, 64, 48000.0f);
    f32 energy = 0.0f;
    for (f32 s : buf) energy += std::fabs(s);
    EXPECT(energy > 0.5f);

    audio.SetMuted(true);
    audio.RenderSamples(buf, 64, 48000.0f);
    energy = 0.0f;
    for (f32 s : buf) energy += std::fabs(s);
    EXPECT(Approx(energy, 0.0f));
}

void TestSolarisGameLoopAndMeshes() {
    SolarisGame game;
    game.Initialize();
    EXPECT(game.Phase() == GamePhase::Title);
    game.StartGame();
    EXPECT(game.Phase() == GamePhase::Playing);

    // Drive straight north from (0, 8) through Citadel Gate relay at (0, -20)
    InputState empty{};
    TouchDriveControls drive{}; drive.gas = true; drive.boost = true;
    for (int i = 0; i < 120; ++i) {
        game.Update(empty, drive, 1.0f / 60.0f);
    }
    EXPECT(game.World().LitRelayCount() >= 1);
    EXPECT(game.Score() >= 500);

    // Verify all new procedural game meshes generate non-empty indexed geometry
    EXPECT(!GenerateRoverChassisMesh().indices.empty());
    EXPECT(!GenerateWheelMesh(0.52f, 0.44f).indices.empty());
    EXPECT(!GeneratePineTreeMesh().indices.empty());
    EXPECT(!GenerateRockMesh().indices.empty());
    EXPECT(!GenerateRelayArchMesh().indices.empty());
    EXPECT(!GenerateCrystalMesh().indices.empty());
    EXPECT(!GenerateRampMesh(3.6f, 6.8f, 3.6f).indices.empty());
    EXPECT(!GenerateGliderMesh().indices.empty());
    EXPECT(!GenerateWaterPlaneMesh(760.0f, 32, -1.6f).indices.empty());
    EXPECT(!GenerateTerrainChunkMesh(-256, -256, 128, 12).indices.empty());

    EXPECT(DetectGpuVendor(0x5143, "Adreno (TM) 750") == GpuVendor::QualcommAdreno);
    EXPECT(SelectAutoQualityPreset(GpuVendor::ArmMali, 8192ull * 1024 * 1024) == QualityPreset::High);
}

} // namespace

int main() {
    TestCoreMathMemoryECS();
    TestWorldTerrainAndChunks();
    TestRoverPhysicsTrafficWeatherAudio();
    TestSolarisGameLoopAndMeshes();
    std::cout << "NOVA / Solaris Drift Tests: " << gTestsPassed << " passed, " << gTestsFailed << " failed\n";
    return gTestsFailed == 0 ? 0 : 1;
}
