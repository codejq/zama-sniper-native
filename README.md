# Zama Sniper Native

Zama Sniper: Open World rebuilt on **Godot 4.7 with C++** (GDExtension). It has a Forward+ renderer on desktop and a Mobile renderer on phones, with quality presets and AI level of detail, so it stays smooth on old CPUs and phones.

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
| `linux-debug` | `libzama.linux.template_debug.x86_64.so` |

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
| V | Third person (whole sniper seen from behind the shoulder) / first person. The scope is always first person. |
| Right click (hold) or Right Shift (tap) | Scope (rifle) / aim down the sights (carbine) |
| Mouse wheel, = / -, Numpad + / - | Zoom in / out while scoped (4x, 8x; 12x later) |
| Shift | Sprint; while scoped, hold your breath to steady the reticle |
| C / Z | Crouch / prone |
| Space | Jump |
| R or Backspace | Reload; R also restarts after you die |
| E, Enter, Numpad Enter | Interact |
| H | Use a medkit (+80 health over 3 s) |
| 1-5, Q, or the wheel when not aiming | 1 sniper rifle, 2 carbine, 3 SMG, 4 shotgun, 5 DMR; Q and the wheel go round the weapons you carry. Each gun is unlocked by taking one from a fallen enemy. |
| Esc | Pause and release the mouse; click to resume |
| F2 | Next quality preset (Low → Medium → High), saved |
| F3 | Performance line on or off |

| Gamepad (Xbox names) | Action |
| --- | --- |
| Left stick | Move |
| Right stick | Look |
| RT | Fire (the pad rumbles) |
| LT | Scope |
| RB, or D-pad up / down | Zoom |
| LB or L3 | Hold breath (L3 also sprints) |
| A | Jump; restart after you die |
| B | Crouch |
| R3 | Prone |
| X | Reload |
| Y | Switch weapon (rifle / carbine) |
| D-pad right | Interact |
| D-pad left | Use a medkit |
| Back / View | Third person / first person |
| Start | Pause; restart after you die |

**Phones.** On phones and touch screens:

- a stick on the left moves you;
- dragging on the right looks around;
- buttons: FIRE, SCOPE, JUMP, CROUCH, RELOAD.


### Spike traps, gifts and civilians

- **Spike traps:** about 45 pits across the valley, some beside the paths to the houses. Each is a dark 2 m hole with stakes and a log frame. Step in and the sniper falls to his death; press R to play the same level again (same seed, same map).
- **Gifts:** one wrapped present in every house, each a different kind: First Aid (full health), Medkits (+2), Ammo Crate, Armour Vest, Double Damage (60 s), Swift Boots (+35 % speed, 60 s), Iron Skin (half damage taken, 45 s), Trap Finder (every pit glows red, 90 s). Walk into it to take it; effects still running are listed above the health bar.
- **Civilians:** shooting a civilian, child or dog costs half your power (health and armour).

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
- **Tanks**: six patrol, one round the village and the rest on loops across open country. They spot you like the robots do, turn the turret, stop and shell you from 35 m or closer (3.5 m splash), and hear gunfire up to 90 m away. They take 4 rifle hits (400 armour: 100 per rifle round, 25 per carbine round). You win when every robot, soldier and tank is down.
- **Civilians**: about half live round the village houses and run indoors; the rest are families out in the valley (one in sight of the start) who run from gunfire and crouch. Households mix adults and children in everyday clothes, and many have a dog. Civilians show their faces; soldiers wear balaclavas. Don't shoot them.

## Command-line options

Put these after `--`, for example `tools\run.cmd -- --quality=low --seed=7`.

| Option | Effect |
| --- | --- |
| `--quality=low\|medium\|high` | Force a preset (otherwise it is detected on first run and saved). |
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

To try the phone renderer on a PC, add Godot's own flag **before** `--`:

```powershell
tools\run.cmd --rendering-method mobile -- --quality=low
```

## Licence and credits

- The code in this folder: same licence as the Zama Sniper repo.
- The art: all CC0 (see [CREDITS.md](CREDITS.md)).
- Godot: MIT.
