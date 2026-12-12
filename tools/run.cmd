@echo off
rem Runs the game (or the editor with -e). Extra arguments go to Godot.
rem   tools\run.cmd                 play
rem   tools\run.cmd -e              open the Godot editor
rem   tools\run.cmd -- --bench=30   30 s benchmark, prints FPS and exits
set GODOT=%~dp0godot\Godot_v4.7.2-stable_win64.exe
if not exist "%GODOT%" (
  echo Godot not found. Run tools\get-godot.ps1 first.
  exit /b 1
)
"%GODOT%" --path "%~dp0..\game" %*
