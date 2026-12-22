# Dependencies

## Milestone 1 (v0.1.0) — Zero External Source Dependencies
All engine code in `v0.1.0` is original C++20 and Java with zero vendored third-party libraries.

### Build & Runtime Toolchain
| Tool / Library | Version | Source | Purpose |
|---|---|---|---|
| Android SDK Platform | `android-35` (minSdk 26, targetSdk 35) | Android SDK | Java APIs, `NativeActivity`, `PowerManager` thermal API |
| Android Build-Tools | `35.0.0` | Android SDK | `aapt2`, `d8`, `zipalign`, `apksigner` |
| Android NDK | `27.3.13750724` | Android SDK | Clang C++20 cross-compiler, `android_native_app_glue`, Vulkan headers, `glslc`, `spirv-val`, `c++_shared` |
| CMake | `3.22.1` (Android) / `3.28+` (host) | Android SDK / Ubuntu | Native build orchestration |
| Gradle / AGP | Gradle `8.8` / AGP `8.6.1` | Host / Google Maven | APK & AAB packaging |
| Vulkan Loader | `libvulkan.so` (Android system) | Android NDK sysroot | GPU rendering API |
| Android Log & Native | `liblog.so`, `libandroid.so` | Android NDK sysroot | Logging, `AAssetManager`, `ANativeWindow`, input events |
| JDK | OpenJDK `21` (Java 17 bytecode target) | Ubuntu | Gradle & Java compilation |

## Planned Dependencies (Future Phases)
- **Jolt Physics** (MIT) — Phase 4 rigid body, character, and vehicle physics
- **Oboe** (Apache 2.0) — Phase 8 low-latency Android audio engine
- **cgltf / tinygltf** (MIT) — Phase 3 glTF 2.0 / GLB asset loading
- **ufbx** (MIT/Unlicense) — Phase 3 FBX asset importing
- **KTX-Software / Basis Universal** (Apache 2.0) — Phase 3 KTX2/ASTC/ETC2 compressed texture pipeline
