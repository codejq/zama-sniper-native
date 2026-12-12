@echo off
rem Runs the game on a computer with no graphics card: the OpenGL compatibility
rem renderer (much faster than Vulkan in software) and the Potato preset.
rem Extra arguments go to the game, for example: tools\run-cpu.cmd --level=3
set GODOT=%~dp0godot\Godot_v4.7.2-stable_win64.exe
if not exist "%GODOT%" (
  echo Godot not found. Run tools\get-godot.ps1 first.
  exit /b 1
)
"%GODOT%" --path "%~dp0..\game" --rendering-method gl_compatibility -- --quality=potato %*
