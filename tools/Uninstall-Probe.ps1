param(
    [string]$GameDir = "G:\Games\Trial\REPLACED"
)
$ErrorActionPreference = "Stop"
$Proxy = Join-Path $GameDir "winhttp.dll"
$ModDir = Join-Path $GameDir "ReplacedVR"

if (Test-Path $Proxy) { Remove-Item -Force $Proxy; Write-Host "Removed $Proxy" }
if (Test-Path $ModDir) { Remove-Item -Recurse -Force $ModDir; Write-Host "Removed $ModDir" }
Write-Host "REPLACED restored to clean vanilla state."
