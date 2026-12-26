# Zama Sniper Native

Zama Sniper: Open World rebuilt on **Godot 4.7 with C++** (GDExtension). It has a Forward+ renderer on desktop and a Mobile renderer on phones, with quality presets and AI level of detail, so it stays smooth on old CPUs and phones.

It is a campaign of **seven missions in seven worlds**, with vehicles to drive, close combat, a career with ranks, an Armoury, stars and daily orders, and a graphics preset that runs on computers with no graphics card.

The full plan, architecture and roadmap are in **[docs/PLAN.md](docs/PLAN.md)**.

## Quick start (Windows)

You need:

- Visual Studio 2022 or newer (or Build Tools) with the C++ workload, which includes CMake and Ninja;
- Python 3;
- internet access the first time.

```powershell
powershell -ExecutionPolicy Bypass -File tools\get-godot.ps1   # downloads Godot 4.7.2 into tools\godot (checksum verified)
tools\build.cmd                                               # builds game\bin\libzama.windows.template_debug.x86_64.dll
tools\run.cmd                                                 # plays
```

**First run.** The first run imports the assets, which takes about a minute. To do it up front, run this once:

```powershell
tools\godot\Godot_v4.7.2-stable_win64_console.exe --headless --path game --import
```

**Art.** The art is already in `game/assets`. To download it again or change it, run `py -3 tools/fetch_assets.py` (needs Pillow; the rifle step needs Node.js).

**No graphics card?** Run `tools\run-cpu.cmd` (Windows) or `tools/run-cpu.sh` (Linux). It starts the game on the OpenGL compatibility renderer with the Potato preset. The game also notices a software renderer by itself and switches (see below).

## Campaign: seven worlds

The game opens on the main menu. Each mission is its own world, built from the same generator with a different land, sky, weather, enemy mix and goal. Finishing a mission unlocks the next one (later ones also need a rank). Choosing a mission (or going back to the menu) shows a loading screen while the world is built, so the game never looks frozen.

| # | World | Look and weather | Goal | Vehicles |
| --- | --- | --- | --- | --- |
| 1 | Green Valley | Summer valley, photo sky | Eliminate every robot, soldier and tank | jeep |
| 2 | Dust Ridge | Desert ridges, sandstorm dust | Destroy the 6-tank armoured column | 2 jeeps, quad bike |
| 3 | Frost Pass | Snowy pine pass, falling snow | Take out 3 gold-crested commanders | 2 quad bikes |
| 4 | Marsh Delta | Wet marsh with ponds, rain | Blow up 4 fuel depots | 2 quad bikes |
| 5 | Autumn Highlands | Red and gold forest at sunset, falling leaves | Steal the intel from the far house and reach the extraction flare | 2 jeeps, quad bike |
| 6 | Ash Wastes | Volcanic rock and a lava lake (it kills), falling ash | Hold the radio mast for 3:30 while waves hunt you | jeep, armoured truck |
| 7 | Iron Citadel | A walled town at night, lit windows, rain | Bring down the Warlord, a giant rocket-firing mech | 2 jeeps, quad bike, armoured truck |

Each mission has three stars: finish it, finish under the par time, and a bonus challenge (no civilians hurt, 3 vehicle kills, 3 headshots, 2 knife kills, take under 100 damage, 45 % accuracy, or a 200 m kill).

## Career and rewards

Everything is earned by playing. There is nothing to buy with real money, no random boxes and no gambling; every reward is shown before you earn it.

- **Score and combo:** kills give points (headshots, knife kills, long shots and kills on unaware enemies add bonuses). Kills within 5 s of each other build a combo up to x5. Two, three or four kills within 2 s give DOUBLE KILL, TRIPLE KILL and RAMPAGE medals.
- **Killstreaks:** every 6 kills without dying earns, in turn, a recon drone (marks every enemy within 200 m for 25 s), an airstrike on the largest enemy group, and a supply drop.
- **Rank:** 30 ranks from Recruit up, from XP earned in missions. The results screen shows stars, XP, credits, promotions, medals and records.
- **Armoury:** spend credits on 9 upgrades (damage, 12x scope, magazine, reload, health, armour, grenades, medkits, vehicle armour). Some need a rank.
- **Daily orders:** three small goals a day with known rewards, and a bonus for playing on consecutive days.
- **Medals:** 25 achievements, each worth 100 credits.

The career is saved in `user://profile.cfg`. Settings > Reset career starts again.

## Vehicles and close combat

- **Driving:** walk up to a jeep, quad bike or armoured truck and press E (pad: D-pad right). W / S drive, A / D steer, Space is the handbrake (slide round corners), E gets out. Each vehicle has its own gearbox (the gear shows on screen), engine sound, suspension, dust and skid marks, and a headlight at night. The vehicle follows the ground, stops at walls, trunks and deep water, and runs enemies down. Its armour takes most of each hit on you; if it is wrecked it explodes and throws you out.
- **Mounted gun:** the jeep and the truck have a machine gun. Aim with the mouse (or right stick) and click (RT) to fire. It overheats if you hold it too long. Its rounds hurt tanks.
- **Knife (F):** kills a soldier outright from up close and badly hurts a robot. On an enemy that hasn't noticed you, it is a silent takedown.
- **Grenades (G):** thrown in an arc, they bounce and explode after 2.2 s. You start with 3 (more with upgrades). Careful: your own blast hurts you too, and civilians.
- **Missiles (X):** fly straight where you aim (auto-aim's lead included) and burst on the first thing they meet, birds and drones too. You carry 6 per mission; an Ammo Crate adds 2 (10 at most). They arm after 5 m, so one fired into a wall at your feet is a dud.

## Birds and drones

Ten kinds fly over every world. None of them has to be killed to finish a mission.

- **Red bird:** a friend that glows red. Shoot it for 150 points and 40 health.
- **Crow, hawk, eagle, vulture:** dive at you and peck (6 to 18 damage), then climb away and come back later. Eagles and vultures take two rifle rounds.
- **Scout drone and gun drone:** keep their distance and shoot (single shots, or bursts of three).
- **Kamikaze drone:** dives at you and explodes.
- **Bomber drone:** hovers over you and drops bombs.
- **Heavy drone:** tough; fires rockets from about 45 m.

Rounds, the vehicle gun, grenades and missiles bring them down, and each one shot down gives points. A new one flies in a while later. They are not physics bodies, so auto-aim, line of sight and the enemy AI work exactly as before: auto-aim only ever picks robots, soldiers and tanks.

## Visual Studio

Open the folder: **File → Open → Folder → `zama-sniper-native`**. Visual Studio reads `CMakePresets.json`.

1. Choose the **windows-debug** configuration.
2. Build with **Build → Build All**.
3. To run with breakpoints in the C++ code, set up a launch target as in [docs/PLAN.md §9](docs/PLAN.md#9-debugging-in-visual-studio).

Presets:

| Preset | Output |
| --- | --- |
| `windows-debug` | `libzama.windows.template_debug.x86_64.dll`: used by the editor and `tools\run.cmd` |
| `windows-release` | `libzama.windows.template_release.x86_64.dll`: for exported builds |
| `android-arm64-debug` / `android-arm64-release` | `libzama.android.<target>.arm64.so`: needs `ANDROID_NDK_ROOT` |
| `linux-debug` / `linux-release` | `libzama.linux.<target>.x86_64.so` |
| `ios-arm64-debug` / `ios-arm64-release` | `libzama.ios.<target>.arm64.dylib`: on a Mac with Xcode |

After rebuilding the DLL, restart the game. The Godot editor reloads the extension by itself.

## Controls

The keys are the same as the original browser game. Both layouts work at once.

| Keyboard and mouse | Action |
| --- | --- |
| W / S or Up / Down | Move forward / back |
| A / D or Home / End | Strafe |
| Left / Right arrows, or mouse | Turn |
| Page Up / Insert, Page Down / Delete, or mouse | Look up / down |
| Left click or Ctrl | Fire (rifle: one shot per click, ready again after 0.3 s, 10-round magazine; carbine: hold for automatic fire) |
| T | Auto-aim on / off (on at the start) |
| Tab or middle click | Auto-aim: next target |
| V | View: third person (behind the shoulder), face view (in front of him, looking at his face) and first person, in turn. Moving and aiming work the same in every view. The scope is always first person. |
| Right click (hold) or Right Shift (tap) | Scope (rifle) / aim down the sights (carbine) |
| Mouse wheel, = / -, Numpad + / - | Zoom in / out while scoped (4x, 8x; 12x later) |
| Shift | Sprint; while scoped, hold your breath to steady the reticle |
| C / Z | Crouch / prone |
| Space | Jump |
| R or Backspace | Reload; R also restarts after you die |
| E, Enter, Numpad Enter | Get in or out of a vehicle; skip the mission-complete screen |
| F, mouse back button | Knife |
| G, mouse forward button | Throw a grenade |
| X | Fire a missile |
| M | Back to the menu (while paused, dead or after the mission) |
| H | Use a medkit (+80 health over 3 s) |
| 1-5, Q, or the wheel when not aiming | 1 sniper rifle, 2 carbine, 3 SMG, 4 shotgun, 5 DMR; Q and the wheel go round the weapons you carry. Each gun is unlocked by taking one from a fallen enemy. |
| Esc | Pause and release the mouse; click to resume |
| F2 | Next quality preset (Potato → Low → Medium → High → Ultra), saved |
| F3 | Performance line on or off |

| Gamepad (Xbox names) | Action |
| --- | --- |
| Left stick | Move |
| Right stick | Look |
| RT | Fire (the pad rumbles) |
| LT | Scope |
| RB, or D-pad up / down | Zoom |
| L3 | Sprint; hold breath while scoped |
| LB | Throw a grenade |
| Paddle 1 | Fire a missile |
| R3 | Knife |
| A | Jump (brake while driving); restart after you die |
| B | Crouch |
| Back / View | Prone |
| X | Reload |
| Y | Switch weapon (rifle / carbine) |
| D-pad right | Get in or out of a vehicle |
| D-pad left | Use a medkit |
| Share / Capture | Next view (third person, face view, first person) |
| Start | Pause; restart after you die |

**Phones, tablets and touch screens.** Touch controls are on from the start on Android and iOS. On a PC with a touch screen they appear the moment you touch it, and hide again when you use the keyboard, mouse or a pad.

- A stick on the left moves you; drag anywhere on the right to look around.
- FIRE: tap for one shot, hold for automatic guns, and drag from it to aim while you fire.
- SCOPE, JUMP, CROUCH, RELOAD, KNIFE, GRENADE, MISSILE (with the number left under it), WEAPON (next gun), VIEW (third person, face view, first person) and a pause button (II).
- Near a vehicle a big gold DRIVE button shows, and a message says to tap it. While driving, the stick drives and steers, BRAKE is the handbrake, the gold EXIT button gets out and FIRE works the mounted gun.
- The menus use bigger letters and larger buttons on phones and tablets.
- Paused or dead: RESUME, RETRY and MENU buttons. The Android back button opens the pause menu, or goes back a page in the menus.
- Buttons stay clear of the notch and rounded corners, and the phone vibrates on hits and explosions.


### Spike traps, gifts and civilians

- **Spike traps:** about 45 pits across the valley, some beside the paths to the houses. Each is a dark 2 m hole with stakes and a log frame. Step in and the sniper falls to his death; press R to play the same level again (same seed, same map).
- **Gifts:** one wrapped present in every house, each a different kind: First Aid (full health), Medkits (+2), Ammo Crate, Armour Vest, Double Damage (60 s), Swift Boots (+35 % speed, 60 s), Iron Skin (half damage taken, 45 s), Trap Finder (every pit glows red, 90 s). Walk into it to take it; effects still running are listed above the health bar.
- **Civilians:** shooting a civilian, child or dog costs half your power (health and armour).

### Computers without a graphics card

- **Potato preset:** made for computers whose processor draws the graphics. 60 % resolution, no shadows, a 220 m view, a third of the trees, no grass, fewer enemies and civilians, light weather particles.
- **Detected on first run:** when the graphics are drawn in software (llvmpipe, SwiftShader, Microsoft Basic Render Driver and similar), the game picks Potato.
- **Automatic renderer switch:** if such a computer starts on the Forward+ renderer (Vulkan in software is very slow), the game saves Potato, writes `override.cfg` beside an exported game so later launches start on the OpenGL compatibility renderer, and restarts itself on it.
- **Ultra:** on a strong graphics card, Ultra adds 4 shadow cascades with an 8192 map, a 720 m view, screen-space indirect light and volumetric fog light shafts in the worlds that have them.

Tested here with Mesa llvmpipe (no GPU): every world runs on the compatibility renderer with Potato or Low.

### Auto quality on slow graphics cards

The game watches its own frame rate. When it drops under 40 FPS and the graphics card is what is slow, it steps down, one step per second (two when very slow):

1. 3D resolution to 85 % (FSR upscaled)
2. MSAA and SSAO off
3. resolution 75 %
4. lighter sun shadows (2 cascades, 2048 map, shorter distance)
5. resolution 65 %
6. resolution 55 %, glow off

The trees, grass, view distance and enemies stay as they are. When the frame rate comes back (GPU under 9 ms), it steps back up after 5 s.
If it is still under 28 FPS after every step (or the processor is the limit), and the run is less than a minute old, it saves the next lighter preset and restarts on it.

## Playing

- **Enemies**: 70 robots (1.8x human size, visor cyan / amber / red by mood) and about 26 human soldiers in squads of two or three (fatigues, helmets, balaclavas), on High.
- **They fight like the browser game's**: a round passing within about 4 m sends them diving for cover. When one of them is shot (hit or killed), the whole squad, and anyone within 30 m, sprints to cover that really hides them from where the shot came from (a house, a big rock or tree, or a fold in the ground), crouches there with a lowered hitbox, and stays down 5 to 9 s (robots 3.5 to 7.5 s), each for its own time so they don't all reappear together. Once alert, assault enemies bound from cover to cover towards you, flankers swing round to your side, and inside 10 m they shoot and sidestep.
- **Loot**: every robot or soldier you kill drops its gun, marked by a coloured beacon. Robots carry the carbine; soldiers carry any of four guns. Walk up to it to take it: the first of a kind unlocks it, later ones give its rounds, and each comes with 25 armour (which soaks up 60 % of each hit) and a medkit.

  | Gun | Beacon | Magazine | Fire | Notes |
  | --- | --- | --- | --- | --- |
  | Carbine | amber | 24 | automatic | 34 damage, 1.6x sights |
  | SMG | green | 32 | automatic, very fast | 22 damage, short range |
  | Shotgun | red | 6 | one per click | 9 pellets of 20, deadly up close |
  | DMR (marksman rifle) | blue | 12 | one per click | 75 damage, 3x scope |
- **Auto-aim**: standing still, the sniper turns onto any enemy within 15 m by itself, and onto any enemy that has just shot at you (in the last 6 s) however far away it is, so you only fire; other far enemies you aim at yourself, and while you walk or run it never turns you. It picks enemies it can actually hit (never through a wall or a civilian): first those that can see you, then the closest and those nearest the crosshair, and moves on to the next as soon as one falls. The shot is led for movement and raised for bullet drop, so a locked shot (red brackets) hits. Rifle: chest first (a rifle round kills anywhere), the head if only that shows; carbine: the head. Moving the mouse or stick takes over for half a second.
- **Sound**: everything is synthesised, as in the browser game (no audio files): each gun has its own shot (the shotgun booms and racks its pump), bolt and reload clicks, footsteps on the grass (louder running, soft crouched), landing, wind that rises and falls with leaves rustling, enemy fire and near misses, tank cannons and explosions, robot alerts, people chatting by their houses, screams and barking when they panic.
- **Weapons from the start**: the sniper carries all five weapons from the beginning (rifle, carbine, SMG, shotgun, DMR, each with a magazine and a spare load), so 1-5, Q and the wheel switch at once; guns taken from fallen enemies add their rounds.
- **Clean screen while moving**: all on-screen text and gauges fade out while the sniper walks or runs (not while scoped) and come back as soon as he stops.
- **Edge of the valley**: an invisible fence a little inside the rim hills stops the sniper running off the world.
- **Sprinting**: hold Shift with forward to run for as long as you like. Stamina only makes the scope drift a little more just after a long run.
- **Windows Shift question**: holding or tapping Shift no longer brings up the Sticky Keys / Filter Keys question while the game runs (the shortcut is switched off and restored when the game closes; if you use those features they stay on).
- **Health**: the sniper has 200 health. It comes back by itself (5 a second) after 8 s without being hit. You start with 3 medkits (carry up to 5); each heals 80 over 3 s. Every carbine you take from a fallen enemy comes with a medkit.
- **Guards and hunters**: two squads in three guard their own ground: they patrol, fight and take cover within 25 m of their post and never chase you across the valley, so you have to go and find them. The other squads hunt as before: they come when they hear shots or get a radio call.
- **Tanks**: each mission has its own number (six in Dust Ridge), one round the village and the rest on loops across open country. They spot you like the robots do, turn the turret, stop and shell you from 35 m or closer (3.5 m splash), and hear gunfire up to 90 m away. They take 4 rifle hits (400 armour: 100 per rifle round, 25 per carbine or mounted-gun round); grenades hurt them too.
- **Civilians**: about half live round the village houses and run indoors; the rest are families out in the valley (one in sight of the start) who run from gunfire and crouch. Households mix adults and children in everyday clothes, and many have a dog. Civilians show their faces; soldiers wear balaclavas. Don't shoot them.

## Command-line options

Put these after `--`, for example `tools\run.cmd -- --quality=low --seed=7`.

| Option | Effect |
| --- | --- |
| `--quality=potato\|low\|medium\|high\|ultra` | Force a preset (otherwise it is detected on first run and saved). |
| `--level=N` | Play mission N (1-7) straight away, skipping the menu (locked missions too). |
| `--menu`, `--menu-page=N` | Open the menu (the default with no other option), on page N (0 main, 1 missions, 2 Armoury, 3 orders and medals, 4 settings). |
| `--at-vehicle` | Start in the mission's first vehicle. |
| `--melee-at=S`, `--grenade-at=S` | Use the knife or throw a grenade at that time (for testing). |
| `--win-at=S` | Win the mission at that time and go to the results screen (for testing; it does count towards the career). |
| `--no-renderer-switch` | Stay on Forward+ even with a software renderer. |
| `--seed=N` | World and enemy layout seed (default 1). The same seed gives the same world. |
| `--at-trap` | Start 6 m from a spike trap, facing it. |
| `--at-gift=N` | Start inside house N, facing its gift. |
| `--mortal` | Screenshot runs can die (normally they are invincible). |
| `--no-auto` | Turn off auto quality. |
| `--auto-step=N` | Force auto-quality step N (0–6) and keep it, to see how a step looks. |
| `--max-fps=N` | Cap the frame rate, to try auto quality as if on a slow machine. |
| `--bench=SECONDS` | Autopilot benchmark: prints `BENCH ... avg_fps ... low1_fps`, writes `user://bench.txt`, then quits. |
| `--shot=PATH.png` | Save a screenshot after `--shot-delay` seconds (default 5), then quit. The player cannot die. |
| `--spawn=village` / `--spawn=robot` | Start facing the village, or right next to a robot (for checking visuals). |
| `--spawn=civilian[:N]` | Start in front of civilian N (default 0). Add `--solo` to hide everyone else. |
| `--vm-cam=side\|front\|top\|wide` | Look at the first-person arms and rifle from outside (for posing them). `--vm-debug` prints the arm joint positions. |
| `--scope` | Start scoped in. |
| `--spawn=soldier` | Start next to a soldier. |
| `--spawn=tank` | Start 45 m from the first tank. Add `--tank-cam` for a camera beside it, `--kill-tank` to destroy it, `--solo` to hide the robots. |
| `--gun=N` | Start with every gun, N in hand (0 carbine, 1 SMG, 2 shotgun, 3 DMR). `--fp` starts in first person. |
| `--body-cam`, `--crouch`, `--prone` | Look at the third-person sniper from the side; start crouched or prone. |
| `--far` | With `--spawn=robot` / `soldier`: stand about 35 m away instead. `--ai-debug` prints each nearby enemy's hiding state and whether you can see it when the screenshot is taken. |
| `--fire-at=SECONDS` | Fire one shot at that time (with `--spawn=robot` / `soldier`: watch the kill, the drop and the squad taking cover). |
| `--carbine` | Start with the carbine in hand. |
| `--where` | Print the player's and every civilian's position. |
| `--touch` | Show the phone touch controls on a PC. |
| `--no-perf` | Hide the performance line (it is off by default on phones; F3 toggles it). |
| `--vehicle=N` | With `--at-vehicle`: start in vehicle N of the mission. |
| `--drive-test` | Drive the vehicle by itself (throttle, turns, handbrake) for checking how it handles. |
| `--sky-test` | Line every kind of bird and drone up ahead, hovering (for checking how they look). `--sky-attack` does the same but lets them attack. |
| `--look-cam=vehicle[:N]`, `--look-cam=soldier`, `--look-cam=flyer:N` | A camera beside the mission's vehicle N (default 0), the nearest soldier or (with `--sky-test`) bird or drone N (0 red bird, 1 crow, 2 hawk, 3 eagle, 4 vulture, 5 to 9 drones), looking at it (for checking models). |
| `--drone-aim-test` | One gun drone attacks from off to the side: auto-aim should turn onto it and the shots it lays should bring it down (the log prints the target twice a second). Add `--spawn=soldier` to check it next to a soldier. |
| `--sky-shoot` | Shoot the nearest bird or drone five times with the rifle and once with a missile, printing the score (for testing hits). |
| `--face-view` | Start in the face view. |
| `--loading-shot` | With `--menu`: put the loading screen up and keep it there (for screenshots). |
| `--sound-test=PATH.wav` | Render every action sound to a WAV file, print its levels, then quit. Used as the CI smoke test. |

To try the phone renderer on a PC, add Godot's own flag **before** `--`:

```powershell
tools\run.cmd --rendering-method mobile -- --quality=low
```

## Phones: Android and iOS

The game uses the Mobile renderer on phones and the same C++ code as on desktop.

- **Android:** build both Android presets (needs `ANDROID_NDK_ROOT`), then in Godot use Project > Export > Android. The presets in `game/export_presets.cfg` make an arm64 APK.
- **iOS:** on a Mac with Xcode, build `ios-arm64-release` (and `ios-arm64-debug`), then export the iOS preset. Godot writes an Xcode project; open it, pick your team and run it on a device.

## Building in GitHub Actions

`.github/workflows/build.yml` runs on every push to `main`, on pull requests, and by hand (Actions > Build > Run workflow). It:

1. builds the C++ library for Linux, Windows, macOS (arm64 and x86_64 in one file), Android (debug and release) and iOS;
2. imports the project and runs `--sound-test` as a smoke test;
3. exports Linux and Windows builds, an Android debug APK and an Android release APK;
4. exports the Android app bundle for Google Play (`com.quantumbilling.zamasniper`, Gradle build, target API 36). A `v*` tag, or a manual run with **publish** ticked, sends it to the Google Play production track; the version name is the tag (or the `VERSION` file) and the version code the run number. Release notes are in `distribution/whatsnew/`;
5. on macOS, exports the Xcode project and compiles it for iPhone without signing;
6. on macOS, exports the Mac app (one app for Apple Silicon and Intel, ad-hoc signed) and runs the smoke test in it;
7. packs every platform into release files (the **release-files** artifact).

### Making a release

Set the version in the `VERSION` file, then push a tag with the same number:

```bash
git tag v1.0.0
git push origin v1.0.0
```

The workflow builds everything and makes a GitHub release with the Windows zip, the Linux tar.gz, the macOS zip, the Android APK (signed, or the debug APK when there is no keystore), the Google Play bundle when it is signed, the unsigned iOS IPA and `SHA256SUMS.txt`. A tag that doesn't match `VERSION` stops the run before anything is published. If GitHub's Mac runners are too busy to start the macOS or iOS job, the release still goes out with the other platforms; use **Re-run failed jobs** on that run to add the Mac and iOS files. The same tag also sends the app bundle to Google Play production when the Google Play secrets are set.

The builds are under the run's **Artifacts**. With no secrets set, everything still builds: the Android release APK is unsigned and the iOS app is unsigned, so it can't be installed on a phone as it is.

To sign, add these under Settings > Secrets and variables > Actions:

| Secret | What it is |
| --- | --- |
| `ANDROID_KEYSTORE_BASE64` | Your Android release keystore file, base64 encoded (`base64 -w0 release.keystore`) |
| `ANDROID_KEYSTORE_ALIAS` | The key alias in that keystore |
| `ANDROID_KEYSTORE_PASSWORD` | The keystore password |
| `GOOGLE_PLAY_JSON_KEY` | The Google Play service account key (JSON) that publishes the app bundle |
| `APPLE_TEAM_ID` | Your Apple Developer team ID (10 characters) |
| `IOS_P12_BASE64` | Your Apple distribution certificate and key as a .p12 file, base64 encoded |
| `IOS_P12_PASSWORD` | The .p12 password |
| `IOS_PROVISION_PROFILE_BASE64` | The provisioning profile for `com.codejq.zamasniper`, base64 encoded |

With the Android secrets the workflow makes a signed release APK. With the Apple secrets it also makes a signed Xcode archive.

## Licence and credits

- The code in this folder: same licence as the Zama Sniper repo.
- The art: all CC0 (see [CREDITS.md](CREDITS.md)).
- Godot: MIT.
