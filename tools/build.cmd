@echo off
rem Builds the C++ extension from a plain terminal.
rem   tools\build.cmd               -> windows-debug   (what the editor loads)
rem   tools\build.cmd windows-release
rem Visual Studio users can just open the folder and pick the preset instead.
setlocal
set PRESET=%1
if "%PRESET%"=="" set PRESET=windows-debug

for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set VSDIR=%%i
if "%VSDIR%"=="" (
  echo Visual Studio C++ tools not found. Install "Desktop development with C++".
  exit /b 1
)
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1

cd /d "%~dp0.."
cmake --preset %PRESET% || exit /b 1
cmake --build --preset %PRESET% || exit /b 1
echo Built %PRESET% into game\bin
