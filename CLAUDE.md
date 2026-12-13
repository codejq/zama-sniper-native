# Zama Sniper Native: project context

An original open-world sniper game: Godot 4.7.2 runtime, all game code in C++ as a GDExtension (`native/src`). The Godot scene is a single `ZamaGame` node; everything else is built in code. Read `docs/PLAN.md` for the architecture and code map, and `README.md` for controls and command-line options.

## Build and run

- Presets are in `CMakePresets.json`: `windows-*`, `linux-*`, `android-arm64-*` (needs `ANDROID_NDK_ROOT`), `ios-arm64-*` and `macos-*` (universal arm64 + x86_64) on macOS with Xcode. Each writes `game/bin/libzama.<platform>.<target>.<arch>`, which `game/zama.gdextension` lists.
- Linux: `cmake --preset linux-debug && cmake --build --preset linux-debug -j4`, then `godot --path game`.
- godot-cpp 10.0.0-stable is fetched by CMake (URL and SHA-256 in `CMakeLists.txt`). Offline, pass `-DFETCHCONTENT_SOURCE_DIR_GODOT-CPP=<path>`.
- No GPU: `godot --rendering-method gl_compatibility --path game -- --quality=potato`.
- Screenshots without a display: `xvfb-run -a godot --rendering-method gl_compatibility --path game --resolution 1280x720 -- --quality=potato --no-auto --level=N --shot=out.png`.
- Smoke test: `godot --headless --path game -- --sound-test=out.wav` (loads the library, renders every sound, quits).

## CI

`.github/workflows/build.yml` builds the library for every platform and exports Linux, Windows, macOS, Android and iOS (unsigned unless the secrets listed in the README are set). A `v*` tag matching `VERSION` also makes a GitHub release with every platform's files. Exports use `game/export_presets.cfg`; never put keys or passwords there.

## Conventions

- Many sources use CRLF line endings (`git ls-files --eol` shows which). Keep each file's existing endings.
- Debug and test switches are user args after `--` (see the README table). Add new ones there too.
- Touch input goes through `TouchState` in `common.h`, filled by `TouchControls` in `hud.cpp`.
- Sound is synthesised in code (`audio.cpp`, `audio_bank.cpp`); there are no audio files.
- Art in `game/assets` is CC0 and committed (see `CREDITS.md`).
- Keep the game original: genre mechanics only, no real-money purchases, loot boxes or gambling.
- Every change must still run on computers with no graphics card (compatibility renderer, Potato preset).
