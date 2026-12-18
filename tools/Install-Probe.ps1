param(
    [string]$GameDir = "G:\Games\Trial\REPLACED"
)
$ErrorActionPreference = "Stop"
$OutDir = Join-Path $PSScriptRoot "..\build\out"
$ModDir = Join-Path $GameDir "ReplacedVR"
$XrLoader = "D:\Documents\Antigravity\VR_Modding\wolongvr\build\openxr_loader.dll"

if (-not (Test-Path (Join-Path $GameDir "Replaced.exe"))) {
    throw "Replaced.exe not found in $GameDir"
}

New-Item -ItemType Directory -Force -Path $ModDir | Out-Null
Copy-Item -Force (Join-Path $OutDir "winhttp.dll") (Join-Path $GameDir "winhttp.dll")
Copy-Item -Force (Join-Path $OutDir "ReplacedVR\ReplacedVRNative.dll") (Join-Path $ModDir "ReplacedVRNative.dll")
Copy-Item -Force $XrLoader (Join-Path $ModDir "openxr_loader.dll")

Write-Host "Installed ReplacedVR 0.1.0 into $GameDir"
Get-Item (Join-Path $GameDir "winhttp.dll"), (Join-Path $ModDir "ReplacedVRNative.dll"), (Join-Path $ModDir "openxr_loader.dll") | Select-Object FullName,Length,LastWriteTime
