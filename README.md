# NOVA ENGINE ANDROID — SOLARIS DRIFT

Original, modular, Android-first AAA mobile 3D game engine written in **C++20** with **Vulkan**, **AAudio**, **Android NDK**, **CMake**, **Gradle**, **JNI**, and **NativeActivity** — powering **SOLARIS DRIFT**, a playable 3D open-world sci-fi rover exploration game.

## Direct Download — SOLARIS DRIFT v1.1.0 (ARM64 Android)
- **Download APK (2.0 MB, Android 8.0+ / API 26+, Vulkan 1.0+):** https://github.com/Vin9424/solaris-drift-android/raw/main/dist/SolarisDrift-v1.1.0-arm64.apk
- **Download AAB (635 KB):** https://github.com/Vin9424/solaris-drift-android/raw/main/dist/SolarisDrift-v1.1.0-arm64.aab
- **SHA-256 Checksums:** https://github.com/Vin9424/solaris-drift-android/raw/main/dist/SHA256SUMS.txt
- See [Documentation/GAME_SOLARIS_DRIFT.md](Documentation/GAME_SOLARIS_DRIFT.md) for world design, objective, weather, audio synth, and controls.

> **Verification Status:** `v1.1.0` passed headless **Mesa Vulkan (`lavapipe`) + Khronos Validation Layer (`0 errors, 0 warnings`)**, all 10 SPIR-V shaders validated (`spirv-val`), **150/150** host C++20 unit & placement regression tests, APK v2 signature verification, and 16 KB ELF alignment. Physical Android device touch-UI/AAudio/Mali-Adreno runtime testing is still pending.

## Implemented Capabilities (v0.1.0)

- **Android Platform (`Engine/Android`, `AndroidApp`)**
  - `NovaActivity` extending `android.app.NativeActivity` (edge-to-edge immersive fullscreen, cutout support, screen-on flag, runtime Vulkan capability check with user-facing dialog).
  - Native lifecycle handling via `android_native_app_glue` (`APP_CMD_INIT_WINDOW`, `TERM_WINDOW`, `WINDOW_RESIZED`, `GAINED_FOCUS`, `LOST_FOCUS`, `PAUSE`, `RESUME`, `LOW_MEMORY`, `CONFIG_CHANGED`, `DESTROY`) with clean Vulkan surface destruction and recreation.
  - Multi-touch input (`1`-finger orbit, `2`-finger pinch zoom, `2`-finger pan, double-tap reset), hardware keyboard (`WASD`/`QE`/arrows), and gamepad joystick axis routing.
  - Android `onTrimMemory`, `PowerManager` thermal status listener (API 29+), display refresh rate/DPI reporting, and internal/external storage path discovery forwarded over JNI.
  - Quick JNI control overlay (`Q` quality preset cycle, `FPS` cap cycle `30/45/60/90/120`, `ORBIT` toggle, `RESET` camera, `HUD` toggle) — every button invokes a real native engine action.
  - ARM64 (`arm64-v8a`) APK and AAB builds configured with 16 KB page-size ELF alignment (`-Wl,-z,max-page-size=16384`).
- **Vulkan Mobile Renderer (`Engine/Vulkan`, `Engine/Renderer`, `Shaders`)**
  - Vulkan 1.1 instance/device creation (with Vulkan 1.0 fallback), Android surface creation, unified graphics+present queue preference, and safe validation-layer opt-in.
  - Mobile GPU vendor detection (`Qualcomm Adreno`, `ARM Mali/Immortalis`, `Imagination PowerVR`, `Samsung Xclipse`, `Google SwiftShader`) and capability probing (`ASTC LDR`, `ETC2`, `samplerAnisotropy`, `shaderInt16`, `multiDrawIndirect`, VRAM heaps).
  - Swapchain respecting Android `preTransform` rotation (`0°/90°/180°/270°`), auto-probed depth format (`D32_SFLOAT` / `D24_UNORM_S8_UINT` / `D16_UNORM`), SRGB detection, and TBDR-friendly render pass (`LOAD_OP_CLEAR`, depth `STORE_OP_DONT_CARE`).
  - Double-buffered frames-in-flight (`2`), 96-byte push constants (under Vulkan's 128-byte mobile minimum), RAII buffers/textures with staging uploads.
  - Procedural **atmospheric sky dome** (`sky.vert/frag`) with Mie glow, solar disc, animated clouds, and ACES filmic tone mapping.
  - **Cook-Torrance GGX PBR shader** (`pbr_basic.vert/frag`) with LOW-tier fast path, procedural building facades, hemisphere sky bounce, Fresnel reflection sheen, exponential distance fog, ACES tone mapping, and sRGB-aware output.
  - **Frustum culling** (Gribb-Hartmann planes for Vulkan `[0,1]` depth) and distance/tier culling.
  - **Built-in Vulkan Bitmap-Font Telemetry HUD** (`hud.vert/frag`, `HudOverlay`): live FPS, frame time ms, target FPS cap, GPU name & Vulkan API version, resolution, quality preset, thermal status, draw calls, culled object count, triangle count, process RSS RAM, tracked GPU VRAM, camera coordinates, and active touch count.
  - **3D Open-World Preview Scene**: seamless terrain mesh with central plaza, crossroad highways with dashed lane lines, rolling hills/peaks, rotating crystal beacon & satellites, PBR calibration spheres, modular city towers scaled by quality tier, and street pylons.
- **Core, Memory, ECS & Profiling (`Engine/Core`, `Engine/Graphics`, `Engine/Platform`, `Engine/Profiling`)**
  - Header-only C++20 3D math (`Vec2/3/4`, `Quat`, `Mat4`, Vulkan `[0,1]` Y-flip perspective, `OrthoVulkan`, `PreRotateZ`, `AABB`, `Frustum`).
  - Cache-friendly dense `Registry` ECS (`TransformComponent`, `MeshRendererComponent`, `LightComponent`, `NameComponent`).
  - `ArenaAllocator` and thread-safe `MemoryTracker` with per-category budgets, peak usage, low-memory callbacks, and `/proc/self/statm` RSS tracking.
  - Rolling 60-frame `Profiler` and target FPS frame pacer (`30/45/60/90/120`).
  - `QualityPresets` (`LOW`, `MEDIUM`, `HIGH`, `ULTRA`) with auto-selection.
  - Host Linux C++20 unit test suite (`Tests/NovaEngineTests.cpp`).

## Planned Subsystems (Phases 3–10)

The directories below contain architecture plans only (not implemented yet):
`Physics`, `Vehicles`, `Animation`, `AI`, `Navigation`, `World`, `Terrain`, `Water`, `Weather`, `Audio`, `Scripting`, `Assets`, `Editor`, `Plugins`, `ThirdParty`.
See [Documentation/MILESTONES.md](Documentation/MILESTONES.md) for the full 10-phase roadmap.

## Reproducible Build

### Prerequisites
- Linux x86_64 host (tested on Ubuntu 24.04)
- JDK 21 (or 17+), Gradle 8.8
- Android SDK `platforms;android-35`, `build-tools;35.0.0`, `platform-tools`
- Android NDK `27.3.13750724` (provides Clang C++20, Vulkan headers, `glslc`, `spirv-val`)
- CMake `3.22.1` (Android SDK) + CMake `3.22+` / Ninja (host unit tests)

### One-Command Build & Test
```bash
cd NOVA_ENGINE
bash Scripts/build_android.sh
```

This script:
1. Compiles and validates all GLSL shaders to SPIR-V (`AndroidApp/assets/shaders/*.spv`) using NDK `glslc` and `spirv-val`.
2. Builds and runs host C++20 unit tests (`nova_engine_tests`) via CMake + Ninja + CTest.
3. Cross-compiles `libnova_engine.so` for `arm64-v8a` and packages both:
   - Debug APK: `AndroidApp/app/build/outputs/apk/debug/app-debug.apk`
   - Debug AAB: `AndroidApp/app/build/outputs/bundle/debug/app-debug.aab`

Optional x86_64 emulator build:
```bash
gradle :AndroidApp:app:assembleDebug -PenableX86_64=true
```

### Installing on a Connected Android Device
```bash
adb install -r AndroidApp/app/build/outputs/apk/debug/app-debug.apk
adb shell am start -n com.novaengine.app/.NovaActivity
adb logcat -s NOVA_APP NOVA_VK NOVA_SWAP NOVA_REND NOVA_MEM
```

## Documentation
- [Architecture](Documentation/ARCHITECTURE.md)
- [Milestones & Roadmap](Documentation/MILESTONES.md)
- [Changelog](Documentation/CHANGELOG.md)
- [Dependencies](Documentation/DEPENDENCIES.md)
