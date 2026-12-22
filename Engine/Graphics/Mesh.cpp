#include "Graphics/Mesh.h"
#include "Terrain/WorldTerrain.h"
#include <cmath>

namespace nova {

namespace {
void AppendMeshTransformed(MeshData& dst, const MeshData& src, const Mat4& xform, const Vec4* overrideColor = nullptr) {
    const u32 base = static_cast<u32>(dst.vertices.size());
    dst.vertices.reserve(dst.vertices.size() + src.vertices.size());
    dst.indices.reserve(dst.indices.size() + src.indices.size());
    for (const auto& v : src.vertices) {
        Vertex nv{};
        nv.position = xform.TransformPoint(v.position);
        nv.normal = xform.TransformVector(v.normal).Normalized();
        nv.uv = v.uv;
        nv.color = overrideColor ? *overrideColor : v.color;
        dst.vertices.push_back(nv);
    }
    for (u32 idx : src.indices) {
        dst.indices.push_back(base + idx);
    }
}

void AppendBox(MeshData& dst, const Vec3& center, const Vec3& size, const Vec4& col) {
    MeshData b = GenerateBoxMesh(size.x, size.y, size.z, col);
    AppendMeshTransformed(dst, b, Mat4::Translation(center));
}

void AppendCone(MeshData& dst, const Vec3& baseCenter, f32 radius, f32 height, u32 slices, const Vec4& col) {
    const Vec3 apex = baseCenter + Vec3(0, height, 0);
    for (u32 i = 0; i < slices; ++i) {
        const f32 a0 = (static_cast<f32>(i) / static_cast<f32>(slices)) * kTwoPi;
        const f32 a1 = (static_cast<f32>(i + 1) / static_cast<f32>(slices)) * kTwoPi;
        const Vec3 p0 = baseCenter + Vec3(std::cos(a0) * radius, 0, std::sin(a0) * radius);
        const Vec3 p1 = baseCenter + Vec3(std::cos(a1) * radius, 0, std::sin(a1) * radius);
        const Vec3 n = Vec3::Cross(apex - p0, p1 - p0).Normalized();
        const u32 base = static_cast<u32>(dst.vertices.size());
        dst.vertices.push_back({p0, n, {0, 1}, col});
        dst.vertices.push_back({p1, n, {1, 1}, col});
        dst.vertices.push_back({apex, n, {0.5f, 0}, col});
        dst.indices.push_back(base + 0);
        dst.indices.push_back(base + 2);
        dst.indices.push_back(base + 1);
    }
}
} // namespace

void MeshData::ComputeBounds() noexcept {
    if (vertices.empty()) {
        localBounds = {};
        return;
    }
    Vec3 mn = vertices[0].position;
    Vec3 mx = vertices[0].position;
    for (const auto& v : vertices) {
        mn = Vec3::Min(mn, v.position);
        mx = Vec3::Max(mx, v.position);
    }
    localBounds = {mn, mx};
}

MeshData GenerateBoxMesh(f32 width, f32 height, f32 depth, const Vec4& tint) {
    MeshData mesh;
    const f32 hx = width * 0.5f;
    const f32 hy = height * 0.5f;
    const f32 hz = depth * 0.5f;

    struct Face { Vec3 n; Vec3 p[4]; };
    const Face faces[6] = {
        {{ 0,  0,  1}, {{-hx, -hy,  hz}, { hx, -hy,  hz}, { hx,  hy,  hz}, {-hx,  hy,  hz}}},
        {{ 0,  0, -1}, {{ hx, -hy, -hz}, {-hx, -hy, -hz}, {-hx,  hy, -hz}, { hx,  hy, -hz}}},
        {{ 1,  0,  0}, {{ hx, -hy,  hz}, { hx, -hy, -hz}, { hx,  hy, -hz}, { hx,  hy,  hz}}},
        {{-1,  0,  0}, {{-hx, -hy, -hz}, {-hx, -hy,  hz}, {-hx,  hy,  hz}, {-hx,  hy, -hz}}},
        {{ 0,  1,  0}, {{-hx,  hy,  hz}, { hx,  hy,  hz}, { hx,  hy, -hz}, {-hx,  hy, -hz}}},
        {{ 0, -1,  0}, {{-hx, -hy, -hz}, { hx, -hy, -hz}, { hx, -hy,  hz}, {-hx, -hy,  hz}}},
    };
    const Vec2 uvs[4] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
    mesh.vertices.reserve(24);
    mesh.indices.reserve(36);
    for (u32 f = 0; f < 6; ++f) {
        const u32 base = static_cast<u32>(mesh.vertices.size());
        for (int i = 0; i < 4; ++i) mesh.vertices.push_back({faces[f].p[i], faces[f].n, uvs[i], tint});
        mesh.indices.push_back(base + 0);
        mesh.indices.push_back(base + 1);
        mesh.indices.push_back(base + 2);
        mesh.indices.push_back(base + 0);
        mesh.indices.push_back(base + 2);
        mesh.indices.push_back(base + 3);
    }
    mesh.ComputeBounds();
    return mesh;
}

MeshData GenerateSphereMesh(f32 radius, u32 slices, u32 stacks, const Vec4& tint) {
    MeshData mesh;
    slices = slices < 6 ? 6 : slices;
    stacks = stacks < 4 ? 4 : stacks;
    for (u32 y = 0; y <= stacks; ++y) {
        const f32 v = static_cast<f32>(y) / static_cast<f32>(stacks);
        const f32 phi = v * kPi;
        const f32 sp = std::sin(phi), cp = std::cos(phi);
        for (u32 x = 0; x <= slices; ++x) {
            const f32 u = static_cast<f32>(x) / static_cast<f32>(slices);
            const f32 theta = u * kTwoPi;
            const Vec3 n(sp * std::cos(theta), cp, sp * std::sin(theta));
            mesh.vertices.push_back({n * radius, n, {u, v}, tint});
        }
    }
    const u32 stride = slices + 1;
    for (u32 y = 0; y < stacks; ++y) {
        for (u32 x = 0; x < slices; ++x) {
            const u32 i0 = y * stride + x, i1 = i0 + 1, i2 = i0 + stride, i3 = i2 + 1;
            mesh.indices.push_back(i0); mesh.indices.push_back(i1); mesh.indices.push_back(i2);
            mesh.indices.push_back(i1); mesh.indices.push_back(i3); mesh.indices.push_back(i2);
        }
    }
    mesh.ComputeBounds();
    return mesh;
}

MeshData GeneratePyramidMesh(f32 baseSize, f32 height, const Vec4& tint) {
    MeshData mesh;
    const f32 h = baseSize * 0.5f;
    const Vec3 apex(0, height, 0);
    const Vec3 c[4] = {{-h, 0, h}, {h, 0, h}, {h, 0, -h}, {-h, 0, -h}};
    auto pushTri = [&](const Vec3& a, const Vec3& b, const Vec3& d) {
        const Vec3 n = Vec3::Cross(b - a, d - a).Normalized();
        const u32 base = static_cast<u32>(mesh.vertices.size());
        mesh.vertices.push_back({a, n, {0, 1}, tint});
        mesh.vertices.push_back({b, n, {1, 1}, tint});
        mesh.vertices.push_back({d, n, {0.5f, 0}, tint});
        mesh.indices.push_back(base + 0); mesh.indices.push_back(base + 1); mesh.indices.push_back(base + 2);
    };
    pushTri(c[0], c[1], apex); pushTri(c[1], c[2], apex);
    pushTri(c[2], c[3], apex); pushTri(c[3], c[0], apex);
    pushTri(c[0], c[2], c[1]); pushTri(c[0], c[3], c[2]);
    mesh.ComputeBounds();
    return mesh;
}

MeshData GenerateCylinderMesh(f32 radius, f32 length, u32 slices, bool alongXAxis, const Vec4& tint) {
    MeshData mesh;
    slices = slices < 6 ? 6 : slices;
    const f32 half = length * 0.5f;
    for (u32 i = 0; i < slices; ++i) {
        const f32 a0 = (static_cast<f32>(i) / slices) * kTwoPi;
        const f32 a1 = (static_cast<f32>(i + 1) / slices) * kTwoPi;
        const f32 c0 = std::cos(a0), s0 = std::sin(a0);
        const f32 c1 = std::cos(a1), s1 = std::sin(a1);
        Vec3 p0, p1, p2, p3, n0, n1;
        if (alongXAxis) {
            p0 = {-half, c0 * radius, s0 * radius}; p1 = {half, c0 * radius, s0 * radius};
            p2 = {half, c1 * radius, s1 * radius};  p3 = {-half, c1 * radius, s1 * radius};
            n0 = {0, c0, s0}; n1 = {0, c1, s1};
        } else {
            p0 = {c0 * radius, -half, s0 * radius}; p1 = {c1 * radius, -half, s1 * radius};
            p2 = {c1 * radius,  half, s1 * radius}; p3 = {c0 * radius,  half, s0 * radius};
            n0 = {c0, 0, s0}; n1 = {c1, 0, s1};
        }
        const u32 base = static_cast<u32>(mesh.vertices.size());
        mesh.vertices.push_back({p0, n0, {0, 0}, tint});
        mesh.vertices.push_back({p1, alongXAxis ? n0 : n1, {1, 0}, tint});
        mesh.vertices.push_back({p2, n1, {1, 1}, tint});
        mesh.vertices.push_back({p3, alongXAxis ? n1 : n0, {0, 1}, tint});
        mesh.indices.push_back(base + 0); mesh.indices.push_back(base + 2); mesh.indices.push_back(base + 1);
        mesh.indices.push_back(base + 0); mesh.indices.push_back(base + 3); mesh.indices.push_back(base + 2);
    }
    mesh.ComputeBounds();
    return mesh;
}

MeshData GenerateTerrainChunkMesh(f32 minX, f32 minZ, f32 chunkSize, u32 resolution) {
    MeshData mesh;
    resolution = resolution < 4 ? 4 : resolution;
    const f32 step = chunkSize / static_cast<f32>(resolution);
    const u32 stride = resolution + 1;
    mesh.vertices.reserve(stride * stride);
    mesh.indices.reserve(resolution * resolution * 6);

    for (u32 z = 0; z <= resolution; ++z) {
        for (u32 x = 0; x <= resolution; ++x) {
            const f32 wx = minX + static_cast<f32>(x) * step;
            const f32 wz = minZ + static_cast<f32>(z) * step;
            const f32 wy = WorldTerrain::SampleHeight(wx, wz);
            const Vec3 n = WorldTerrain::SampleNormal(wx, wz);
            const Vec4 col = WorldTerrain::SampleColor(wx, wz, wy);
            const Vec2 uv(static_cast<f32>(x) / resolution, static_cast<f32>(z) / resolution);
            mesh.vertices.push_back({{wx, wy, wz}, n, uv, col});
        }
    }
    for (u32 z = 0; z < resolution; ++z) {
        for (u32 x = 0; x < resolution; ++x) {
            const u32 i0 = z * stride + x, i1 = i0 + 1, i2 = i0 + stride, i3 = i2 + 1;
            mesh.indices.push_back(i0); mesh.indices.push_back(i2); mesh.indices.push_back(i1);
            mesh.indices.push_back(i1); mesh.indices.push_back(i2); mesh.indices.push_back(i3);
        }
    }
    mesh.ComputeBounds();
    return mesh;
}

MeshData GenerateTerrainRoadGridMesh(f32 worldSize, u32 resolution) {
    return GenerateTerrainChunkMesh(-worldSize * 0.5f, -worldSize * 0.5f, worldSize, resolution);
}

MeshData GenerateWaterPlaneMesh(f32 worldSize, u32 resolution, f32 waterY) {
    MeshData mesh;
    const f32 half = worldSize * 0.5f;
    const f32 step = worldSize / static_cast<f32>(resolution);
    const u32 stride = resolution + 1;
    mesh.vertices.reserve(stride * stride);
    mesh.indices.reserve(resolution * resolution * 6);
    for (u32 z = 0; z <= resolution; ++z) {
        for (u32 x = 0; x <= resolution; ++x) {
            const f32 wx = -half + static_cast<f32>(x) * step;
            const f32 wz = -half + static_cast<f32>(z) * step;
            mesh.vertices.push_back({{wx, waterY, wz}, {0, 1, 0},
                                     {static_cast<f32>(x) / resolution, static_cast<f32>(z) / resolution},
                                     {0.08f, 0.42f, 0.58f, 0.85f}});
        }
    }
    for (u32 z = 0; z < resolution; ++z) {
        for (u32 x = 0; x < resolution; ++x) {
            const u32 i0 = z * stride + x, i1 = i0 + 1, i2 = i0 + stride, i3 = i2 + 1;
            mesh.indices.push_back(i0); mesh.indices.push_back(i2); mesh.indices.push_back(i1);
            mesh.indices.push_back(i1); mesh.indices.push_back(i2); mesh.indices.push_back(i3);
        }
    }
    mesh.ComputeBounds();
    return mesh;
}

MeshData GenerateRoverChassisMesh() {
    MeshData m;
    const Vec4 bodyMain{0.92f, 0.94f, 0.97f, 1.0f};   // Pearl white chassis
    const Vec4 accentOrange{0.98f, 0.36f, 0.12f, 1.0f}; // Solar racing stripe
    const Vec4 darkFrame{0.11f, 0.13f, 0.17f, 1.0f};  // Carbon skid/underbody
    const Vec4 glass{0.08f, 0.24f, 0.38f, 1.0f};      // Tinted cockpit canopy

    // Underbody skid plate & main sculpted hull (+Z = forward!)
    AppendBox(m, {0.0f, 0.08f, 0.0f},  {2.05f, 0.36f, 4.30f}, darkFrame);
    AppendBox(m, {0.0f, 0.44f, 0.15f}, {2.22f, 0.46f, 3.85f}, bodyMain);
    // Front sloped hood & racing stripe
    AppendBox(m, {0.0f, 0.64f, 1.25f}, {1.65f, 0.22f, 1.45f}, accentOrange);
    AppendBox(m, {0.0f, 0.32f, 2.15f}, {1.90f, 0.26f, 0.38f}, darkFrame); // Bull bar
    // Cockpit canopy & roof solar panel
    AppendBox(m, {0.0f, 0.96f, -0.22f}, {1.62f, 0.56f, 1.88f}, glass);
    AppendBox(m, {0.0f, 1.28f, -0.35f}, {1.44f, 0.10f, 1.55f}, bodyMain);
    // Rear aero wing + side struts
    AppendBox(m, {-0.80f, 1.05f, -1.85f}, {0.14f, 0.62f, 0.35f}, darkFrame);
    AppendBox(m, { 0.80f, 1.05f, -1.85f}, {0.14f, 0.62f, 0.35f}, darkFrame);
    AppendBox(m, { 0.0f,  1.34f, -1.92f}, {2.10f, 0.12f, 0.48f}, accentOrange);
    // Wheel arch fenders
    AppendBox(m, {-1.12f, 0.56f,  1.32f}, {0.34f, 0.20f, 1.10f}, darkFrame);
    AppendBox(m, { 1.12f, 0.56f,  1.32f}, {0.34f, 0.20f, 1.10f}, darkFrame);
    AppendBox(m, {-1.12f, 0.56f, -1.32f}, {0.34f, 0.20f, 1.10f}, darkFrame);
    AppendBox(m, { 1.12f, 0.56f, -1.32f}, {0.34f, 0.20f, 1.10f}, darkFrame);

    m.ComputeBounds();
    return m;
}

MeshData GenerateWheelMesh(f32 radius, f32 width) {
    MeshData m;
    const Vec4 tire{0.09f, 0.10f, 0.12f, 1.0f};
    const Vec4 rim{0.76f, 0.82f, 0.88f, 1.0f};
    MeshData cyl = GenerateCylinderMesh(radius, width, 12, true, tire);
    AppendMeshTransformed(m, cyl, Mat4::Identity());
    // Endcap spoke crossbars so wheel rotation is super readable!
    AppendBox(m, {0, 0, 0}, {width + 0.04f, radius * 1.15f, radius * 0.26f}, rim);
    AppendBox(m, {0, 0, 0}, {width + 0.04f, radius * 0.26f, radius * 1.15f}, rim);
    m.ComputeBounds();
    return m;
}

MeshData GeneratePineTreeMesh() {
    MeshData m;
    MeshData trunk = GenerateCylinderMesh(0.36f, 2.8f, 7, false, {0.36f, 0.23f, 0.14f, 1.0f});
    AppendMeshTransformed(m, trunk, Mat4::Translation({0, 1.4f, 0}));
    AppendCone(m, {0, 2.2f, 0}, 2.4f, 3.8f, 8, {0.10f, 0.30f, 0.14f, 1.0f});
    AppendCone(m, {0, 4.1f, 0}, 1.85f, 3.2f, 8, {0.13f, 0.38f, 0.18f, 1.0f});
    AppendCone(m, {0, 5.8f, 0}, 1.25f, 2.6f, 8, {0.16f, 0.45f, 0.21f, 1.0f});
    m.ComputeBounds();
    return m;
}

MeshData GenerateRockMesh() {
    MeshData m = GenerateSphereMesh(1.0f, 8, 5, {0.88f, 0.86f, 0.82f, 1.0f});
    // Slightly facet vertices deterministically for crisp low-poly boulder silhouette
    for (std::size_t i = 0; i < m.vertices.size(); ++i) {
        auto& v = m.vertices[i];
        const f32 wobble = 0.82f + 0.30f * std::fabs(std::sin(v.position.x * 3.1f + v.position.z * 2.7f));
        v.position = v.position * wobble;
        if (v.position.y < -0.55f) v.position.y = -0.55f;
    }
    m.ComputeBounds();
    return m;
}

MeshData GenerateRelayArchMesh() {
    MeshData m;
    const Vec4 metal{0.20f, 0.24f, 0.30f, 1.0f};
    const Vec4 trim{0.45f, 0.56f, 0.66f, 1.0f};
    AppendBox(m, {-4.8f, 4.8f, 0.0f}, {1.2f, 9.6f, 1.2f}, metal);
    AppendBox(m, { 4.8f, 4.8f, 0.0f}, {1.2f, 9.6f, 1.2f}, metal);
    AppendBox(m, { 0.0f, 9.8f, 0.0f}, {11.4f, 1.3f, 1.6f}, trim);
    AppendBox(m, {-4.8f, 0.4f, 0.0f}, {2.4f, 0.8f, 2.4f}, trim);
    AppendBox(m, { 4.8f, 0.4f, 0.0f}, {2.4f, 0.8f, 2.4f}, trim);
    m.ComputeBounds();
    return m;
}

MeshData GenerateCrystalMesh() {
    MeshData m;
    AppendCone(m, {0, 0, 0}, 0.72f, 1.25f, 6, {1, 1, 1, 1});
    MeshData bottom;
    AppendCone(bottom, {0, 0, 0}, 0.72f, 1.25f, 6, {0.9f, 0.9f, 1.0f, 1});
    AppendMeshTransformed(m, bottom, Mat4::RotationX(kPi));
    m.ComputeBounds();
    return m;
}

MeshData GenerateRampMesh(f32 halfWidth, f32 halfLength, f32 topHeight) {
    MeshData m;
    const Vec4 deck{0.22f, 0.26f, 0.32f, 1.0f};
    const Vec4 stripe{0.98f, 0.62f, 0.14f, 1.0f};
    const Vec3 fl{-halfWidth, 0, -halfLength};
    const Vec3 fr{ halfWidth, 0, -halfLength};
    const Vec3 bl{-halfWidth, topHeight, halfLength};
    const Vec3 br{ halfWidth, topHeight, halfLength};
    const Vec3 dl{-halfWidth, 0, halfLength};
    const Vec3 dr{ halfWidth, 0, halfLength};

    auto pushQuad = [&](const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d, const Vec4& col) {
        const Vec3 n = Vec3::Cross(b - a, c - a).Normalized();
        const u32 base = static_cast<u32>(m.vertices.size());
        m.vertices.push_back({a, n, {0, 1}, col});
        m.vertices.push_back({b, n, {1, 1}, col});
        m.vertices.push_back({c, n, {1, 0}, col});
        m.vertices.push_back({d, n, {0, 0}, col});
        m.indices.push_back(base + 0); m.indices.push_back(base + 1); m.indices.push_back(base + 2);
        m.indices.push_back(base + 0); m.indices.push_back(base + 2); m.indices.push_back(base + 3);
    };
    auto pushTri = [&](const Vec3& a, const Vec3& b, const Vec3& c, const Vec4& col) {
        const Vec3 n = Vec3::Cross(b - a, c - a).Normalized();
        const u32 base = static_cast<u32>(m.vertices.size());
        m.vertices.push_back({a, n, {0, 1}, col});
        m.vertices.push_back({b, n, {1, 1}, col});
        m.vertices.push_back({c, n, {0.5f, 0}, col});
        m.indices.push_back(base + 0); m.indices.push_back(base + 1); m.indices.push_back(base + 2);
    };

    pushQuad(fl, bl, br, fr, deck);    // Sloped top deck (+Y/up-back normal)
    pushQuad(dl, dr, br, bl, stripe);  // Back wall (+Z normal)
    pushTri(fl, dl, bl, stripe);       // Left side (-X normal)
    pushTri(fr, dr, br, stripe);       // Right side (+X normal)
    m.ComputeBounds();
    return m;
}

MeshData GenerateGliderMesh() {
    MeshData m;
    AppendBox(m, {0, 0, 0}, {0.45f, 0.25f, 2.2f}, {0.95f, 0.96f, 0.98f, 1.0f});
    AppendBox(m, {0, 0.05f, 0.2f}, {5.4f, 0.08f, 0.72f}, {0.18f, 0.72f, 0.95f, 1.0f});
    AppendBox(m, {0, 0.2f, -0.95f}, {1.6f, 0.06f, 0.45f}, {0.98f, 0.42f, 0.14f, 1.0f});
    m.ComputeBounds();
    return m;
}

} // namespace nova
