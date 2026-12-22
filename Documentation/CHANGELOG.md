# Changelog

## v1.0.0 — SOLARIS DRIFT Open-World Game (2026-12-22)
### Added
- **SOLARIS DRIFT**, a playable 3D open-world exploration game built directly on NOVA Engine Android (`C++20` + `Vulkan` + `AAudio`).
- `Engine/Terrain/WorldTerrain.h/cpp`: deterministic `512m × 512m` island heightfield (plaza, 92m ring highway, 4 spokes, lagoon cove, forest pond, desert mesas, alpine snow peaks).
- `Engine/World/OpenWorld.h/cpp`: `4×4 = 16` spatial chunk partitioning, biome props, sliding colliders, 6 jump ramps, 10 boost pads, 12 Solar Relays, 36 Solar Crystals.
- `Engine/Vehicles/RoverVehicle.h/cpp`: Helios MK-IV arcade-sim 4-wheel physics with suspension bounce, drift slip, turbo boost, ramp launching, shallow water drag, rotating/steering wheels.
- `Engine/AI/TrafficSystem.h/cpp`: 6 autonomous ring-highway patrol drones with collision-avoidance yielding and 8 soaring sky-gliders.
- `Engine/Weather/WeatherSystem.h/cpp`: `SUN`, `GOLD`, `MIST`, and `STRM` weather modes blended with Solar Relay grid progress, storm lightning flashes, and 3D rain streaks.
- `Engine/Audio/AudioEngine.h/cpp`: real-time stereo Android `AAudio` procedural synthesizer (zero audio file assets).
- `Engine/Game/SolarisGame.h/cpp`: Title / Playing / Victory loop, scoring, timer, particle bursts, save persistence (`solaris_save.txt`), dynamic cameras (`CHASE`, `FAR`, `HOOD`, `ORBIT`).
- `Shaders/water.vert/frag`: animated ocean/lake wave shader with analytical normals, Fresnel sky reflection, sun specular glitter, crest foam, and fog.
- Upgraded `Renderer.cpp`: 4th Vulkan pipeline (`waterPipeline_`), 16 frustum-culled terrain chunks, mini-radar, compass objective bar, speedometer, boost gauge, title/victory cards, optional debug telemetry.
- Upgraded `NovaActivity.java`: `PLAY` title button, multi-touch steering/gas/brake/boost/drift pads, and real JNI utility pills (`CAM`, `WX`, `SFX`, `Q`, `RST`, `DBG`).
- Expanded `Tests/NovaEngineTests.cpp` to cover terrain, world chunks, rover physics, AI, weather, AAudio DSP output, and gameplay loop.

## v0.1.0 — Milestone 1 (2026-12-22)
### Added
- Complete modular `NOVA_ENGINE` skeleton, dual-mode CMake, Vulkan 1.1 mobile renderer, `NativeActivity` lifecycle, multi-touch input, procedural city preview, bitmap-font HUD, host unit tests, APK & AAB builds.
