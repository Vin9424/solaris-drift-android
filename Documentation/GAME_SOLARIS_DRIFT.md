# SOLARIS DRIFT — Aethel-9 Open World

An original 3D open-world sci-fi off-road exploration game built on **NOVA ENGINE ANDROID** (`C++20`, `Vulkan 1.1`, `AAudio`, `Android NDK 27.3`, `NativeActivity`).

## Premise & World
You pilot the **Helios MK-IV** electric-turbine off-road rover across **Aethel-9** — a seamless **512m × 512m** archipelago partitioned into **4×4 = 16 frustum-culled world chunks** featuring:
- **Central Citadel & Plaza** with skyline towers, solar arches, and paved radial rings
- **92m Ring Highway & 4 Cardinal Spokes** with dashed lane markings, streetlights, and **6 Autonomous Patrol Drones** that yield near the player
- **Emerald Pine Forest & Pond**
- **East Desert Terracotta Canyon, Basalt Rocks & Ancient Obelisks**
- **South-West Crystal Lagoon & Animated Ocean Waves** (custom Fresnel reflection + sun glitter + foam shader)
- **North Alpine Snow Peaks**
- **6 Stunt Jump Ramps** & **10 Speed Boost Pads**
- **8 Soaring Sky-Gliders**

## Gameplay Loop
- **Ignite all 12 Solar Relays** (sky-high glowing cyan pillars turning emerald when lit). Each relay shifts the island atmosphere from misty dusk toward bright midday sunlight!
- **Collect 36 Solar Crystals** for score and instant Turbo Boost charge.
- **Persistent Best Score & Time** saved to Android internal storage (`solaris_save.txt`).
- **4 Dynamic Weather Modes (`WX`)**: `SUN`, `GOLD`, `MIST`, and `STRM` (with wind chop, lightning flashes, 3D falling rain streaks, and synthesized rain noise!).
- **4 Camera Modes (`CAM`)**: `CHASE`, `FAR`, `HOOD`, and `ORBIT` (with speed-based FOV kick and touch-drag peeking!).
- **Real-time Procedural AAudio Synth (`SFX`)**: EV turbine hum, boost whine, tire drift hiss, rain ambience, crystal chimes, relay ignition chords, boost pad whoosh, landing thud, collision bump, and victory fanfare — zero audio file bloat!

## Controls
- **Touch (multi-touch ready):** `◄` / `►` steering, `GAS`, `BRK` (brake/reverse), `BOOST`, `DRIFT`
- **Top-Right Utility Bar:** `CAM`, `WX`, `SFX` (mute), `Q` (`LOW/MED/HIGH/ULTRA`), `RST` (new run), `DBG` (NOVA Engine profiler telemetry)
- **Keyboard / Gamepad:** `WASD` / arrows to drive, `Shift` Boost, `Space` Drift, `C` Camera, `V` Weather, `M` Mute, `R` Restart, `Enter` Play
