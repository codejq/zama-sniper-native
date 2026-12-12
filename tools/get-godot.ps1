# Downloads the pinned Godot editor into tools/godot (not committed).
$ErrorActionPreference = 'Stop'
$ver = '4.7.2-stable'
$dir = Join-Path $PSScriptRoot 'godot'
New-Item -ItemType Directory -Force $dir | Out-Null
$zip = Join-Path $dir "Godot_v${ver}_win64.exe.zip"
Invoke-WebRequest "https://github.com/godotengine/godot/releases/download/$ver/Godot_v${ver}_win64.exe.zip" -OutFile $zip
Expand-Archive $zip -DestinationPath $dir -Force
Remove-Item $zip
Write-Host "Godot $ver is in $dir"
