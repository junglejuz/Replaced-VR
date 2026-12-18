param(
    [string]$GameDir = "",
    [switch]$Yes
)

$ErrorActionPreference = 'Stop'

function Write-Info($msg) { Write-Host $msg -ForegroundColor Cyan }
function Write-Ok($msg)   { Write-Host $msg -ForegroundColor Green }
function Write-Warn($msg) { Write-Host $msg -ForegroundColor Yellow }
function Write-Err($msg)  { Write-Host $msg -ForegroundColor Red }

function Test-IsReplacedDir([string]$dir) {
    if ([string]::IsNullOrWhiteSpace($dir)) { return $false }
    try {
        $exe = [IO.Path]::Combine($dir, "Replaced.exe")
        $ga  = [IO.Path]::Combine($dir, "GameAssembly.dll")
        return (Test-Path -LiteralPath $exe) -and (Test-Path -LiteralPath $ga)
    } catch {
        return $false
    }
}

function Find-ReplacedSteamDir {
    $roots = @()
    foreach ($regPath in @(
        "HKCU:\Software\Valve\Steam",
        "HKLM:\SOFTWARE\WOW6432Node\Valve\Steam",
        "HKLM:\SOFTWARE\Valve\Steam"
    )) {
        try {
            $v = (Get-ItemProperty -Path $regPath -ErrorAction SilentlyContinue).SteamPath
            if (-not $v) { $v = (Get-ItemProperty -Path $regPath -ErrorAction SilentlyContinue).InstallPath }
            if ($v) { $roots += ($v -replace '/', '\') }
        } catch {}
    }
    $libs = New-Object System.Collections.Generic.List[string]
    foreach ($r in ($roots | Select-Object -Unique)) {
        $libs.Add($r)
        $vdf = [IO.Path]::Combine($r, "steamapps", "libraryfolders.vdf")
        if (Test-Path -LiteralPath $vdf) {
            foreach ($line in (Get-Content -LiteralPath $vdf -ErrorAction SilentlyContinue)) {
                if ($line -match '"path"\s+"([^"]+)"') {
                    $p = $Matches[1] -replace '\\\\', '\'
                    if (-not $libs.Contains($p)) { $libs.Add($p) }
                }
            }
        }
    }
    foreach ($lib in $libs) {
        foreach ($folder in @("REPLACED", "Replaced", "REPLACED Demo")) {
            $cand = [IO.Path]::Combine($lib, "steamapps", "common", $folder)
            if (Test-IsReplacedDir $cand) { return $cand }
        }
    }
    return $null
}

function Pick-GameFolder {
    Add-Type -AssemblyName System.Windows.Forms
    $dlg = New-Object System.Windows.Forms.FolderBrowserDialog
    $dlg.Description = "Select your REPLACED game folder (the folder containing Replaced.exe)"
    $dlg.ShowNewFolderButton = $false
    if ($dlg.ShowDialog() -eq [System.Windows.Forms.DialogResult]::OK) {
        return $dlg.SelectedPath
    }
    return $null
}

function Test-IsOurWinhttp([string]$path) {
    if (-not (Test-Path -LiteralPath $path)) { return $false }
    try {
        $bytes = [IO.File]::ReadAllBytes($path)
        $ascii = [Text.Encoding]::ASCII.GetString($bytes)
        return $ascii.Contains("ReplacedVRNative.dll")
    } catch {
        return $false
    }
}

Write-Host ""
Write-Info "============================================"
Write-Info "  REPLACED VR 1.0.0 - Installer"
Write-Info "============================================"
Write-Host ""

# 1. Refuse while REPLACED is running
if (Get-Process -Name "Replaced" -ErrorAction SilentlyContinue) {
    Write-Err "REPLACED is currently running. Please close the game first, then run this installer again."
    exit 1
}

# 2. Locate package files next to this script
$scriptDir = [IO.Path]::GetDirectoryName($MyInvocation.MyCommand.Path)
$filesDir  = [IO.Path]::Combine($scriptDir, "files")
$srcProxy  = [IO.Path]::Combine($filesDir, "winhttp.dll")
$srcNative = [IO.Path]::Combine($filesDir, "ReplacedVR", "ReplacedVRNative.dll")
$srcLoader = [IO.Path]::Combine($filesDir, "ReplacedVR", "openxr_loader.dll")
$srcIni    = [IO.Path]::Combine($filesDir, "ReplacedVR", "ReplacedVR.ini")
$srcUnBat  = [IO.Path]::Combine($scriptDir, "Uninstall-ReplacedVR.bat")
$srcUnPs1  = [IO.Path]::Combine($scriptDir, "Uninstall-ReplacedVR.ps1")

foreach ($req in @($srcProxy, $srcNative, $srcLoader, $srcIni)) {
    if (-not (Test-Path -LiteralPath $req)) {
        Write-Err "Missing package file: $req"
        Write-Err "Please unpack the entire zip before running Install-ReplacedVR.bat."
        exit 1
    }
}

# 3. Find game folder
if ([string]::IsNullOrWhiteSpace($GameDir)) {
    $GameDir = Find-ReplacedSteamDir
}
if (-not (Test-IsReplacedDir $GameDir)) {
    if ($Yes) {
        Write-Err "Could not find REPLACED in: $GameDir"
        exit 1
    }
    Write-Warn "REPLACED was not found automatically in Steam libraries."
    Write-Host "Please choose the folder containing Replaced.exe..."
    $GameDir = Pick-GameFolder
    if (-not (Test-IsReplacedDir $GameDir)) {
        Write-Err "Selected folder does not contain Replaced.exe and GameAssembly.dll. Cancelled."
        exit 1
    }
}

Write-Info "Game folder: $GameDir"

if (-not $Yes) {
    $ans = Read-Host "Install REPLACED VR here? [Y/n]"
    if ($ans -and $ans.Trim().ToLower() -notin @("y", "yes")) {
        Write-Host "Cancelled."
        exit 0
    }
}

# 4. Handle any pre-existing third-party winhttp.dll by chaining it as winhttp_chain.dll
$dstProxy = [IO.Path]::Combine($GameDir, "winhttp.dll")
$dstChain = [IO.Path]::Combine($GameDir, "winhttp_chain.dll")
if ((Test-Path -LiteralPath $dstProxy) -and (-not (Test-IsOurWinhttp $dstProxy))) {
    if (-not (Test-Path -LiteralPath $dstChain)) {
        Write-Warn "Another mod's winhttp.dll was found. Chaining it as winhttp_chain.dll so both keep working."
        Move-Item -LiteralPath $dstProxy -Destination $dstChain
    } else {
        Write-Warn "Existing winhttp_chain.dll already present; keeping it intact."
    }
}

# 5. Copy mod files
$dstModDir = [IO.Path]::Combine($GameDir, "ReplacedVR")
New-Item -ItemType Directory -Force -Path $dstModDir | Out-Null

Copy-Item -LiteralPath $srcProxy  -Destination $dstProxy -Force
Copy-Item -LiteralPath $srcNative -Destination ([IO.Path]::Combine($dstModDir, "ReplacedVRNative.dll")) -Force
Copy-Item -LiteralPath $srcLoader -Destination ([IO.Path]::Combine($dstModDir, "openxr_loader.dll")) -Force

# First install only: never overwrite an existing player settings file
$dstIni = [IO.Path]::Combine($dstModDir, "ReplacedVR.ini")
if (-not (Test-Path -LiteralPath $dstIni)) {
    Copy-Item -LiteralPath $srcIni -Destination $dstIni
    Write-Ok "Created default settings: ReplacedVR\ReplacedVR.ini"
} else {
    Write-Info "Kept your existing settings: ReplacedVR\ReplacedVR.ini"
}

# Copy uninstaller & notices into game folder
if (Test-Path -LiteralPath $srcUnBat) { Copy-Item -LiteralPath $srcUnBat -Destination ([IO.Path]::Combine($GameDir, "Uninstall-ReplacedVR.bat")) -Force }
if (Test-Path -LiteralPath $srcUnPs1) { Copy-Item -LiteralPath $srcUnPs1 -Destination ([IO.Path]::Combine($GameDir, "Uninstall-ReplacedVR.ps1")) -Force }
foreach ($doc in @("README.md", "LICENSE", "THIRD-PARTY-NOTICES.txt")) {
    $sp = [IO.Path]::Combine($scriptDir, $doc)
    if (Test-Path -LiteralPath $sp) {
        Copy-Item -LiteralPath $sp -Destination ([IO.Path]::Combine($dstModDir, $doc)) -Force
    }
}

# 6. Create Start Menu uninstall shortcut (best-effort)
try {
    $startPrograms = [Environment]::GetFolderPath('Programs')
    if ($startPrograms) {
        $smDir = [IO.Path]::Combine($startPrograms, "REPLACED VR")
        New-Item -ItemType Directory -Force -Path $smDir | Out-Null
        $wsh = New-Object -ComObject WScript.Shell
        $sc = $wsh.CreateShortcut([IO.Path]::Combine($smDir, "Uninstall REPLACED VR.lnk"))
        $sc.TargetPath = [IO.Path]::Combine($GameDir, "Uninstall-ReplacedVR.bat")
        $sc.WorkingDirectory = $GameDir
        $sc.Description = "Uninstall REPLACED VR mod"
        $sc.Save()
    }
} catch {}

Write-Host ""
Write-Ok "REPLACED VR 1.0.0 installed cleanly!"
Write-Host ""
Write-Host "How to play:"
Write-Host "  1. Start Virtual Desktop (VDXR) or SteamVR (set as your active OpenXR runtime)."
Write-Host "  2. Launch REPLACED normally. VR starts automatically."
Write-Host "  3. Hold both thumbsticks (L3 + R3) for 0.5 s - or press Insert / F10 - to open the VR menu."
Write-Host "  (To play flat while your VR software is open, pass -novr in Steam launch options.)"
Write-Host ""
