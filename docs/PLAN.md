# Zama Sniper Native: plan

This plan covers moving Zama Sniper: Open World from Three.js in the browser to a native 3D engine. The game must look good on desktop and still run smoothly on older phones and CPUs.

The prototype in this folder already runs. It has:

- a campaign of seven worlds (Green Valley, Dust Ridge, Frost Pass, Marsh Delta, Autumn Highlands, Ash Wastes, Iron Citadel), each with its own mission;
- vehicles (jeep, quad bike, armoured truck), knife and grenades;
- a career: ranks, Armoury upgrades, stars, daily orders, medals, a menu and a results screen;
- the sniper, robots and civilians;
- the AI with level of detail;
- quality presets;
- touch controls.

This document explains the choices behind it, how it is built, and the phases that bring over the rest of the browser game.

## 1. Why Godot 4 with C++

| Option | Verdict |
| --- | --- |
| **Godot 4.7 + C++ (GDExtension)** | **Chosen.** Free (MIT), small runtime (an Android APK is about 30 MB). It has a dedicated *Mobile* renderer (Vulkan, single pass, tuned for tile-based phone GPUs) and *Forward+* for desktop, with the same scene and materials. Jolt physics is built in. C++ through GDExtension runs at native speed, has no garbage collector, and can be opened and debugged in Visual Studio. |
| Godot + Rust (godot-rust / gdext) | Works and is pleasant. Its Android cross-compiling and debugging are less mature than C++ with the NDK, and godot-cpp is maintained by the Godot team itself. Rust is a good choice for later standalone modules such as the agent server. |
| Godot + Go | No maintained GDExtension binding; cgo on Android is painful. Not recommended. |
| Unity | Strong on mobile, but closed source with licence and fee risk. C# only. |
| Unreal Engine 5 | Best for high-end graphics, but heavy on low-end Android (large APK, and Nanite and Lumen are not for phones). Too much engine for this game. |
| Raw Vulkan / bgfx | Total control, but we would rebuild everything the engine gives us: terrain level of detail, shadows, animation, physics, UI, input, export. |

What makes the game slow in the browser is not Three.js itself. It is single-threaded JavaScript, garbage-collection pauses, WebGL draw-call overhead and no level of detail on the AI. The native build fixes all four:

- compiled C++;
- no garbage collector in the hot path;
- MultiMesh batching and visibility ranges;
- a time-budgeted AI director (section 5).

## 2. Layout

```
zama-sniper-native/
  CMakeLists.txt, CMakePresets.json   build (Visual Studio "Open Folder" understands these)
  native/src/                          all game code (C++, GDExtension)
  game/                                the Godot project: project.godot, main.tscn, shaders, assets
    bin/                               built libraries land here (libzama.<platform>.<target>.<arch>)
    shaders/                           terrain, foliage, grass, water (Godot shading language)
    assets/                            CC0 textures, sky, foliage cards, rifle and people models
  game/export_presets.cfg              Linux, Windows, Android and iOS export presets (no secrets)
  tools/                               build.cmd, run.cmd, get-godot.ps1, fetch_assets.py
  .github/workflows/build.yml          CI: native libraries for every platform, then exported builds
  CLAUDE.md                            short project context for coding agents
  docs/PLAN.md                         this file
```

The Godot scene holds a single node, `ZamaGame`. Everything else is built in C++ in `_ready()`, so game logic lives in one place and diffs well. Godot is used as a runtime and renderer, not as a level editor. Hand-placed content (for example a hand-built village) can still be added as `.tscn` scenes later, and C++ will instance them.

## 3. Code map

| File | What it does |
| --- | --- |
| `register_types.cpp` | GDExtension entry point (`zama_library_init`). Registers the classes as *runtime* classes, so they never run inside the editor. |
| `game.cpp/.h` | `ZamaGame`. Reads command-line options, creates the input map, sets up rendering and the environment (HDR sky, AgX tone mapping, fog, SSAO, sun), and builds the world, player, AI and HUD. Handles win and lose, the benchmark and screenshots. |
| `quality.cpp/.h` | Potato, Low, Medium, High and Ultra presets. Potato is for computers with no graphics card; a software renderer is detected and Forward+ switches itself to the compatibility renderer. Detects a preset on first run from the GPU name and platform, saves it to `user://settings.cfg`, and cycles it with F2. |
| `world.cpp/.h` | Procedural Green Valley from one seed: terrain chunks with two levels of detail, heightmap collision, lake, village (houses you can walk into), trees with level of detail, rocks and grass. |
| `trees.cpp/.h` | Procedural fir and broadleaf trees: a textured trunk plus alpha-tested needle and leaf cards with rounded normals. Each tree has a *near* and a *far* mesh. Also makes the grass clumps. |
| `materials.cpp/.h` | Cache of shared materials, so each kind of material has exactly one instance. Covers PBR from Poly Haven textures and the shader materials. |
| `player.cpp/.h` | The sniper, with the browser game's rules except where the player asked otherwise: stand / crouch / prone, sprint with stamina, jump, a 10-round rifle, one shot per click with a 0.3 s bolt, four guns taken from fallen enemies (carbine, SMG, shotgun, DMR: `GUN_SPECS`, box models from `build_gun_mesh`, keys 2-5 / Q / wheel) (reload 1.5 s, slow resupply), auto-aim (`scan_targets` picks the most dangerous enemy in clear line of sight, within 15 m or any distance if it shot at the sniper in the last 6 s, only while standing still, `aim_solution` leads it and allows for drop), third-person body (the male body in a white snow suit, fair-skinned, his face uncovered; V cycles behind the shoulder, a face view from in front and first person; animated by speed and stance, chest leaning with the view, hands bent onto the rifle each frame by the same IK), 200 health that regenerates after 8 s and medkits, scope zoom 4x/8x, breath and sway, ballistic bullets (820 m/s, drop, zeroed at 100 m), recoil. The first-person view model is the Poly Haven rifle held by gloved, camouflage-sleeved arms (the male body drawn arms-only, posed with two-bone IK onto the stock wrist and fore-end). |
| `humans.cpp/.h` | Loads the Quaternius people once, retargets the animations, and bakes each vertex's rest position into CUSTOM0 so `human.gdshader` can dress the body by region. Adds a loose skirt mesh used for long skirts. |
| `actors.cpp/.h` | Robots: the human rig in plate metal with bone-attached armour, helmet, a visor and cores that glow by mood (cyan patrol, amber suspicious, red alert), backpack, antenna and carbine; 1.8x human size. Civilians: everyday clothes from the browser game's palettes (T-shirts or long sleeves, jeans, shorts, skirts), faces uncovered with painted hair (long for women and girls); adults, children (0.55–0.72 scale) and procedural dogs (`build_dog`, trot, tail wag). Soldiers wear balaclavas with an eye slit. |
| `ai_director.cpp/.h` | All AI decisions and movement, on a time budget (section 5). Covers squads, radio, hearing gunfire, line of sight, the browser game's combat tactics (`plan_tactic`, `find_cover` over the world's cover list of trunks and houses, suppression by near misses), guard squads (two in three) leashed to 25 m round their post, and civilians who panic and hide. |
| `tanks.cpp/.h` | Tanks from the browser game (`tank.ts`, `tank-mesh.ts`): routes (village ring, loops and runs clear of houses, trees and water), spotting, turret tracking, halting to fire shells with splash damage, hearing gunfire, 400 armour, burning wrecks. Each is an AnimatableBody3D on the robot layer, tilted to the ground. |
| `flyers.cpp/.h` | Birds and drones, none needed to finish a mission: the red bird (shot down: points and health), crow, hawk, eagle and vulture that dive and peck, and scout, gun, kamikaze, bomber and heavy drones that shoot, explode, bomb or fire rockets. Birds have shaped bodies and feathered wings (alpha-cut panels on `feathers_card.png`, a shoulder and a wrist pivot each, so the tips curl as they flap) and fly low, 30 to 80 m from the sniper; drones have painted bodies, a camera gimbal, arm lights and rotor blur discs. Not physics bodies, so rounds (`bullet_vs_flyers`), the vehicle gun, missiles and blasts test their spheres and nothing else (line of sight, the AI) sees them. Auto-aim asks `attacking_drone` for drones that are attacking the sniper and lays on one unless the enemy it has chosen is itself shooting at him (`Player::scan_targets`; soldiers, robots and tanks are still picked by `scan_ground_targets` exactly as before). Count by preset: 6 on Potato up to 14 on Ultra. |
| `props.cpp/.h` | The Poly Haven props (tyres, jerry cans, ammunition boxes, crates, steel drums) and the MakeHuman rucksack, loaded once and merged into one mesh per prop (a surface per material); `props::merge` also merges the code-built soldier kit and enemy carbine. Used for vehicle wheels and loads, soldiers' rucksacks and the props by the village houses (`World::build_props`, one MultiMesh per kind, no collision). |
| `loading.cpp/.h` | `LoadingScreen`: put up before a scene reload (menu to mission, retry, back to the menu) and drawn for a few frames first, because building the world holds the main thread; the new mission shows it again and fades it out. |
| `effects.cpp/.h` | Pooled tracers and sparks; nothing is allocated during play. |
| `hud.cpp/.h` | HUD drawn with `_draw` (crosshair, scope, health, ammo, messages, performance line). `TouchControls`: on-screen stick, look area and buttons that change with the situation (on foot, near a vehicle, driving, paused or dead), kept inside the display safe area; on from the start on mobile, shown on a PC when the screen is touched and hidden again on keyboard, mouse or pad input; vibration on mobile. They fill the shared `TouchState` in `common.h`. |
| `audio.cpp/.h`, `audio_bank.cpp` | All sound is synthesised in code, no audio files. `audio_bank.cpp` renders realistic one-shot samples once at start-up (each gun's crack and report, mechanical clicks, impacts on dirt, metal and flesh, explosions with distance filtering, knife, grenade, rocket); `audio.cpp` mixes them with the ambient wind and birds, per-level reverb and echo, and an engine synth per vehicle. |
| `audio_test.cpp` | `--sound-test=PATH.wav`: renders a fixed script of every action sound offline, prints peak and loudness per sound and writes a WAV. Used as the CI smoke test. |
| `common.h` | Physics layers, world constants, a deterministic RNG. |
| `levels.cpp/.h` | The seven levels as data: a `WorldStyle` (terrain shape, ground and tree tints, snow, sand, lava, town grid, sky, sun, fog, weather) and a `LevelDef` (objective, enemy and soldier numbers, tanks, vehicles, par time, bonus star, seed, rank to unlock). `world.cpp`, the shaders and the game read the current level's style. |
| `mission.cpp/.h` | The objective of the current level: eliminate, destroy the tanks, assassinate commanders, sabotage fuel depots, take the intel and extract, hold the radio mast against waves, or kill the Warlord boss. Places what it needs (depots, beacons, the boss and its guards), tracks progress and gives the HUD its line and marker. |
| `vehicles.cpp/.h` | Drivable jeep, quad bike and armoured truck built from primitives with a sprung chassis (body roll and pitch), wheels, lights and details: gearbox per vehicle, handbrake drift, suspension, dust and skid marks, a headlight at night, engine sound, obstacle rays, roadkills, a mounted gun with heat, a chase camera with speed FOV and shake, damage shared with the driver, wrecks. |
| `combat.cpp` | `ZamaGame`'s close combat and scoring: knife, grenades, the sniper's missiles (6 per mission, straight flight, armed after 5 m), explosions, enemy rockets, airstrikes, combo, multi-kill medals, killstreaks, weather particles, the loadout from the Armoury, and how a mission ends. |
| `progress.cpp/.h` | The career saved to `user://profile.cfg`: XP and 30 ranks, credits, Armoury upgrades, stars and records per level, 25 achievements, three daily orders picked from the date, the login streak. `Session` carries the chosen level and the last result across scene reloads. No real-money purchases, no random rewards. |
| `menu.cpp/.h` | Main menu, mission select, Armoury, orders and medals, settings and the results screen, drawn in code; mouse, keyboard and gamepad. On phones and tablets (and with `--touch`) the letters are 1.7 times bigger, the buttons fill the height and the list shows names only (details stay in the panel beside it); long lines shrink to fit. |

## 4. Rendering and quality

**Renderers.**

- Desktop uses **Forward+**: SSAO, more shadow cascades, the full post-processing chain.
- Android and iOS use the **Mobile** renderer, set with `rendering_method.mobile="mobile"` in `project.godot`. It is single pass and tile-friendly. Features it lacks (SSAO) are switched off quietly.

**Presets** (`quality.cpp`). Everything that costs time is driven from the preset:

| | Low (most phones) | Medium (recent phones, iGPU) | High (desktop GPU) |
| --- | --- | --- | --- |
| 3D resolution | 70 % + FSR 1 | 85 % + FSR 1 | 100 % |
| MSAA | off | 2x | 2x |
| Sun shadows | off | 50 m, 2048, 2 splits | 110 m, 4096, 4 splits |
| View / tree distance | 280 / 130 m | 420 / 200 m | 600 / 300 m |
| Tree density | 50 % | 80 % | 100 % |
| Grass | none | 32 m, 1.2 clumps/m² | 55 m, 2.6 clumps/m² |
| Ground | 1 texture scale, no normal maps | 2 scales + normal maps | 2 scales + normal maps |
| SSAO | off | off | on (Forward+) |
| Robots / civilians | 30 / 16 | 50 / 24 | 70 / 32 |
| AI raycasts per frame | 8 | 16 | 32 |

**First run.**

- Phones start on Low. They start on Medium when the GPU is an Adreno 7xx/8xx, Mali-G7xx, Immortalis or Apple GPU.
- Desktop starts on High, or on Medium when the GPU is integrated.
- The player can change the preset at any time with F2; a menu toggle comes in phase 2.

**Techniques that keep it fast.**

- **Terrain**:
  - 8×8 chunks of 64 m, each in two meshes: a 2 m grid near, and an 8 m grid beyond 150 m with no shadows.
  - The meshes are swapped by Godot *visibility ranges*, with skirts hiding the cracks between them.
  - A splat shader blends grass, rock, dirt and sand by vertex-colour weights worked out on the CPU from slope, height, forest density and the distance to the lake and plaza.
  - Textures are sampled at two rotated scales to hide tiling.
  - Collision is one 513×513 heightmap.
- **Tree level of detail**:
  - Every tree is in exactly one MultiMesh. Trees within 32/50/70 m of the player (Low/Medium/High) are in the *near* MultiMesh of their variant: full fronds or leaf clusters, with shadows.
  - All other trees are in the *far* MultiMesh of their 128 m area: a few big cards, no shadows.
  - When the player moves 6 m, the buffers are refilled with `MultiMesh.set_buffer`: one memory copy per buffer, no nodes created.
  - Six variants (3 fir, 3 broadleaf) × 16 areas means roughly 100 draw calls cover about 1,400 trees.
- **Foliage cards**: 1024 px leaf sprays (about 400 scanned leaves on twigs) and fir fronds, built by `tools/fetch_assets.py --cards`. They are mipmapped and VRAM-compressed. The shader raises alpha with the mip level, so far crowns keep their coverage instead of thinning and shimmering, and uses alpha-to-coverage when MSAA is on. Near broadleaves have main branches, secondary branches and 120 cards; near firs have 15 whorls of 7–8 fronds.
- **Textures**: every world texture is imported with mipmaps and VRAM compression (BPTC/S3TC on desktop, ETC2/ASTC on phones). Normal maps use the normal-map compression mode.
- **Grass**: one MultiMesh of 14-blade clumps per 32 m patch, only on grassy ground. The shader shrinks blades to nothing before the patch is culled, so grass never pops.
- **Village**: all walls, roofs, wood, stone and glass of every house are merged into one mesh each, which makes the village 5 draw calls.
- **Materials**: one shared instance per kind. Only the sun is a real-time light: no point lights, and the muzzle flash is an emissive sphere.
- **Characters**: the AnimationPlayer runs in *manual* mode and the AI director advances it:
  - every frame near the player;
  - every 2nd frame in the mid tier;
  - every 4th frame far away;
  - not at all while asleep.
- **Fog**: exponential fog with aerial perspective, so the far plane is hidden by haze that takes its colour from the sky.

**Measured** (High, 1280×720, RTX 4060 Ti, Forward+, 70 robots, 32 civilians):

- 180 FPS (vsync cap), 5.6 ms average frame time;
- about 360–520 draw calls, depending on the view;
- CPU about 6.5–7 ms per frame including the debug build's overhead.

Phone numbers are a phase 1 task (section 8).

## 5. AI level of detail (`ai_director.cpp`)

The browser build updates every robot every frame. Here, each actor is in a tier set by its distance to the player:

| Tier | Distance | Moves | Thinks | Animated |
| --- | --- | --- | --- | --- |
| Near | < 70 m | every frame | 10 Hz | every frame |
| Mid | < 180 m | every 2nd frame (double step) | 3 Hz | every 2nd frame |
| Far | beyond | every 4th frame | 1 Hz | every 4th frame; **asleep** while patrolling |

How it works:

- Thinking is spread across frames: each actor starts with a random timer.
- Line-of-sight raycasts come from a **per-frame budget** (8/16/32). When the budget runs out, the rest wait for the next frame. Their timer is still due, so they are first in line.
- Gunfire is heard within 220 m and puts robots into Search.
- A robot that sees the player radios every robot within 90 m, and they come to search.
- Civilians within 90 m panic and run into the nearest house.

The cost of the AI therefore stays flat whether there are 30 robots or 300.

## 6. Physics layers

| Layer | Bit | Used by |
| --- | --- | --- |
| World | 1 | terrain, houses, tree trunks |
| Player | 2 | the sniper |
| Robot | 4 | robots |
| Civilian | 8 | civilians |
| Vehicle | 16 | drivable vehicles (the player and grenades collide with them) |

- Robots and civilians collide only with World, so they never block each other. This is cheap, and crowds do not jam in doorways. The player also collides with robots and civilians.
- Shots and line-of-sight rays test World + Robot + Civilian.
- Physics runs at 60 ticks per second on Jolt.

## 7. Phases

**Phase 0: prototype (done, this folder)**

- One valley with a village, lake, forests and grass.
- The sniper with a scope.
- Robot squads and civilians with AI level of detail.
- Quality presets, touch controls, benchmark and screenshot modes.
- The browser game's key layout, plus full gamepad support (rumble on firing).
- The browser game's player, rifle and robot rules (stances, stamina, breath, ballistics, awareness and moods).
- First-person arms holding the rifle; every person's face covered.
- Builds for Windows in Visual Studio / CMake.

- Human soldiers, cover tactics (suppression, bounding from cover to cover, flanking, sidestepping in range), dropped carbines with armour, and the automatic carbine.
- Civilians spread as in the browser game: villagers by the houses, families out in the valley.

Not ported yet (phase 2): doors, other loot (cash, scope and magazine upgrades, lives) and the portal. Sound is ported: `audio.cpp` synthesises the browser game's sounds (`core/audio.ts`) into one AudioStreamGenerator, panned from the camera, plus guns, footsteps, chatter and wind. `winkeys.cpp` turns off the Windows Sticky / Filter Keys shortcuts while the game runs.

**Phase 1: Android on real devices**

1. Install Android Studio (SDK and NDK r27 or newer), JDK 17, and the Godot 4.7.2 export templates (Editor → Manage Export Templates).
2. `set ANDROID_NDK_ROOT=...`, then `cmake --preset android-arm64-release` and `cmake --build --preset android-arm64-release`. This writes `game/bin/libzama.android.template_release.arm64.so`.
3. In Godot: Project → Export → Add Android preset (arm64-v8a only, ETC2/ASTC, Gradle build off). The first export creates `export_presets.cfg`; commit it without secrets.
4. Sign with **this app's own upload key**, kept with its password outside the repository. Never reuse another app's key.
5. Run `--bench=30` on 3 devices (an old Mali or Adreno 5xx/6xx, a mid-range phone, a flagship). Tune the Low preset until the old phone holds 30 FPS and the mid-range phone 60.

**Phase 2: bring over the browser game's features.** Each one is a self-contained C++ system:

- Menus: start, pause, settings with a quality dropdown, continue.
- Saving the reached world and carried weapons with `ConfigFile` in `user://`.
- Doors that swing, two-storey houses, stairs, and ladders to roofs and watchtowers.
- Loot containers with search-and-hold, and pickups.
- Keycard and portal between worlds.
- Stance-based stealth (crouch and crawl, hiding in bushes) with the eye colours cyan, amber and red.
- Squad tactics:
  - cover search: precompute cover points per area at world build time;
  - bounding and flanking.
- Human soldiers (same rig as the civilians, with fatigues), tanks (a turret on a body), and the robot carbine with automatic fire.
- Family activities (picnics, strolling).
- Sound: Godot `AudioStreamPlayer3D` with a pool and a cap on voices.
- Threat arrows and boxed distance labels on the HUD.

**Phase 3: two more worlds**

- *Dust Ridge*: sand and rock splat, adobe houses, palms and cacti as new tree variants.
- *Frost Pass*: snow splat, bunkers, snowy firs, denser fog.
- Each world is a `WorldStyle` table (textures, tree mix, houses, fog) fed into the same generator.

**Phase 4: agents and determinism**

- The browser game lets LLM agents play through an MCP server (`world/agent/`).
- The native build exposes the same tools over a local WebSocket or stdio bridge from C++. Optionally the server is written in Rust as a separate GDExtension.
- The simulation is already seeded (`--seed=`). For replays, the fixed 60 Hz physics step and the RNG streams must never depend on frame rate. The AI tiers are based on distance, not on timing, which keeps this possible.

**Phase 5: release**

- CI is in place (`.github/workflows/build.yml`): every push and pull request builds the native library for Linux, Windows, Android and iOS, smoke-tests it with `--sound-test`, and exports Linux, Windows, Android (debug APK, release APK) and an unsigned iPhone build. Signing turns on when the repository secrets listed in the README are set.
- Still to do: Play Store upload from a `v*` tag with the Play publisher service account, like the other apps; an App Store or TestFlight upload; a Steam or itch.io build for Windows.
- iOS: the library is built as a `.dylib` with the `ios-arm64-*` presets on macOS; Godot packs it into the Xcode project. The Mobile renderer runs on Metal.

## 8. Risks and how to check them

| Risk | Check / mitigation |
| --- | --- |
| Old phones overheat or throttle | Run `--bench=300` (5 minutes). If FPS falls, lower Low further (render scale 0.6, tree distance 100 m, no grass). Godot can cap FPS at 30 (`Engine.max_fps`). |
| Alpha-tested foliage is expensive on tile GPUs (overdraw) | The far trees are few, large cards. On Low, near distance is 32 m. If needed, add a Low-only far mesh of solid crowns without alpha test. |
| Skinned characters at large counts | Animation level of detail is already in. If needed, the far tier can switch to a static posed mesh (impostor) in a MultiMesh. |
| Godot or godot-cpp upgrades | Both are pinned: Godot 4.7.2, godot-cpp 10.0.0-stable (tarball plus SHA-256 in `CMakeLists.txt`). Upgrade together, on purpose. |

## 9. Debugging in Visual Studio

1. Open the folder in Visual Studio 2022 or newer (File → Open → Folder). It reads `CMakePresets.json`.
2. Pick the **windows-debug** preset and build.
3. Debug → Debug and Launch Settings for `zama`, then set:

   ```json
   {
     "type": "default",
     "project": "CMakeLists.txt",
     "projectTarget": "zama.dll",
     "name": "Run game",
     "exe": "${workspaceRoot}\\tools\\godot\\Godot_v4.7.2-stable_win64_console.exe",
     "args": [ "--path", "${workspaceRoot}\\game" ]
   }
   ```

4. F5 starts Godot with the debugger attached to the game DLL, so breakpoints in `native/src` work.
