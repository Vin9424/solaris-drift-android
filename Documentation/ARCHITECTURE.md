# NOVA Engine Architecture

## Design Philosophy
NOVA Engine is designed **Android-first** for tile-based deferred rendering (TBDR) mobile GPUs such as ARM Mali/Immortalis, Qualcomm Adreno, and Imagination PowerVR, with explicit fallbacks for compatibility and software Vulkan drivers (SwiftShader).

## Directory Layout
```
NOVA_ENGINE/
├── Engine/
│   ├── Core/         # Types, Math (Vulkan clip-space), Log, Timer, MemoryTracker/Arena, ECS
│   ├── Platform/     # DeviceInfo, unified InputManager (touch/gamepad/keyboard)
│   ├── Android/      # android_native_app_glue lifecycle, JNI bridge, android_main
│   ├── Vulkan/       # VulkanContext, VulkanSwapchain, VulkanBuffer, VulkanTexture, VulkanPipeline
│   ├── Graphics/     # QualityPresets, GPU vendor detection, OrbitCamera, procedural Mesh
│   ├── Renderer/     # High-level PBR/Sky/HUD frame loop & frustum culling, HudOverlay
│   ├── Profiling/    # Rolling 60-frame Profiler, RSS/VRAM reporter, FPS frame pacer
│   ├── Physics/      # Planned (Phase 4) — Jolt Physics integration
│   ├── Vehicles/     # Planned (Phase 4) — 4-wheel suspension, drivetrain & touch controls
│   ├── Animation/    # Planned (Phase 5) — skeletal animation, blending, IK, root motion
│   ├── AI/           # Planned (Phase 7) — vehicle traffic, pedestrians, crowd simulation
│   ├── Navigation/   # Planned (Phase 7) — navmesh, pathfinding, road graph
│   ├── World/        # Planned (Phase 6) — chunk streaming & world partitioning
│   ├── Terrain/      # Planned (Phase 6) — heightmap/clipmap streaming terrain
│   ├── Water/        # Planned (Phase 8) — rivers, lakes, ocean reflections/waves
│   ├── Weather/      # Planned (Phase 8) — dynamic sun/moon, rain, wind, fog, lightning
│   ├── Audio/        # Planned (Phase 8) — Oboe 3D spatial audio & streaming
│   ├── Scripting/    # Planned — gameplay scripting runtime
│   ├── Assets/       # Planned (Phase 3) — GLB/glTF/OBJ/FBX/KTX2/ASTC/OGG importer
│   └── Editor/       # Planned (Phase 9) — touch-friendly mobile scene editor
├── AndroidApp/
│   ├── app/          # AGP Android app module (NovaActivity, Manifest, resources)
│   ├── assets/       # Compiled SPIR-V shaders bundled directly into APK/AAB
│   ├── jni/          # NovaJniBridge.h JNI contract
│   └── src/          # Reserved for shared Android Java/Kotlin sources
├── Shaders/          # GLSL 450 sources compiled via NDK glslc -> SPIR-V
├── Tests/            # Host Linux C++20 unit test suite (nova_engine_tests)
├── Scripts/          # compile_shaders.sh, build_android.sh
├── Documentation/    # Architecture, Milestones, Changelog, Dependencies
├── Plugins/          # Reserved for engine plugins
└── ThirdParty/       # Reserved for third-party libraries (Jolt, Oboe, cgltf, etc.)
```

## Mobile Vulkan Optimization Practices Used
1. **TBDR Render Pass Hygiene**: Depth attachment uses `VK_ATTACHMENT_STORE_OP_DONT_CARE` to prevent flushing depth tile memory to DRAM on Mali and Adreno.
2. **Swapchain `preTransform` Handling**: Matches Android surface `currentTransform` directly and applies `Mat4::PreRotateZ` to both 3D projection and 2D HUD ortho matrices, plus un-rotates sky dome rays, eliminating SurfaceFlinger blit overhead.
3. **Compact Push Constants**: `ObjectPushConstants` is strictly 96 bytes (`static_assert <= 128` bytes), guaranteeing compatibility across Android Vulkan hardware.
4. **Adaptive GPU Tiering**: Detects GPU vendor/device name/VRAM and probes `ASTC LDR`, `ETC2`, and `samplerAnisotropy` before selecting default `QualityPreset`.
5. **FIFO Present Mode & Pacing**: Defaults to `VK_PRESENT_MODE_FIFO_KHR` with configurable `30/45/60/90/120` target FPS pacing for thermal and battery stability.
6. **Memory Pressure Handling**: Tracks GPU buffers/images in `MemoryTracker` and downgrades quality tier on Android `onTrimMemory` / `APP_CMD_LOW_MEMORY`.
7. **16 KB Page Alignment**: Links `libnova_engine.so` with `-Wl,-z,max-page-size=16384` for Android 15+ compatibility.
