#!/bin/sh
# Runs the game on a computer with no graphics card: the OpenGL compatibility
# renderer (much faster than Vulkan in software) and the Potato preset.
# Extra arguments go to the game, for example: tools/run-cpu.sh --level=3
# Set GODOT to the Godot 4.7.2 binary if it is not on the PATH.
here="$(cd "$(dirname "$0")" && pwd)"
godot="${GODOT:-godot}"
exec "$godot" --path "$here/../game" --rendering-method gl_compatibility -- --quality=potato "$@"
