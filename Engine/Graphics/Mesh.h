#pragma once

#include "Core/Math.h"
#include "Core/Types.h"
#include <vector>

namespace nova {

struct Vertex {
    Vec3 position{};
    Vec3 normal{};
    Vec2 uv{};
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
};

struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<u32> indices;
    AABB localBounds{};

    void ComputeBounds() noexcept;
};

// Base geometry generators
MeshData GenerateBoxMesh(f32 width, f32 height, f32 depth, const Vec4& tint = {1, 1, 1, 1});
MeshData GenerateSphereMesh(f32 radius, u32 slices, u32 stacks, const Vec4& tint = {1, 1, 1, 1});
MeshData GeneratePyramidMesh(f32 baseSize, f32 height, const Vec4& tint = {1, 1, 1, 1});
MeshData GenerateCylinderMesh(f32 radius, f32 length, u32 slices, bool alongXAxis, const Vec4& tint = {1, 1, 1, 1});

// Open-world game asset generators for Solaris Drift
MeshData GenerateTerrainChunkMesh(f32 minX, f32 minZ, f32 chunkSize, u32 resolution);
MeshData GenerateTerrainRoadGridMesh(f32 worldSize, u32 resolution);
MeshData GenerateWaterPlaneMesh(f32 worldSize, u32 resolution, f32 waterY);
MeshData GenerateRoverChassisMesh();
MeshData GenerateWheelMesh(f32 radius, f32 width);
MeshData GeneratePineTreeMesh();
MeshData GenerateRockMesh();
MeshData GenerateRelayArchMesh();
MeshData GenerateSkyscraperMesh();
MeshData GenerateObeliskMesh();
MeshData GenerateCrystalMesh();
MeshData GenerateRampMesh(f32 halfWidth, f32 halfLength, f32 topHeight);
MeshData GenerateGliderMesh();

} // namespace nova
