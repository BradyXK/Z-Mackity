# Packages a Windows build into Z-Mackity-<version>-Windows.zip.
# Usage: scripts/package-windows.ps1 -BuildDir build -Version 0.1.0 -OutDir dist
param(
    [Parameter(Mandatory = $true)][string]$BuildDir,
    [Parameter(Mandatory = $true)][string]$Version,
    [Parameter(Mandatory = $true)][string]$OutDir
)
$ErrorActionPreference = "Stop"

$root = Split-Path -Parent $PSScriptRoot
$art = Join-Path $BuildDir "ZMackity_artefacts/Release"
$name = "Z-Mackity-$Version-Windows"
$stage = Join-Path ([System.IO.Path]::GetTempPath()) $name

if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force -Path (Join-Path $stage "VST3"), (Join-Path $stage "CLAP"), (Join-Path $stage "Standalone"), $OutDir | Out-Null

Copy-Item -Recurse (Join-Path $art "VST3/Z-Mackity.vst3") (Join-Path $stage "VST3")
Copy-Item (Join-Path $art "CLAP/Z-Mackity.clap") (Join-Path $stage "CLAP")
Copy-Item (Join-Path $art "Standalone/Z-Mackity.exe") (Join-Path $stage "Standalone")

(Get-Content (Join-Path $root "packaging/INSTALL-Windows.txt") -Raw).Replace("@VERSION@", $Version) |
    Set-Content -NoNewline -Encoding utf8 (Join-Path $stage "INSTALL.txt")
Copy-Item (Join-Path $root "LICENSE"), (Join-Path $root "THIRD_PARTY_NOTICES.md") $stage

$zip = Join-Path $OutDir "$name.zip"
if (Test-Path $zip) { Remove-Item -Force $zip }
Compress-Archive -Path $stage -DestinationPath $zip
Remove-Item -Recurse -Force $stage
Write-Host "Created $zip"
