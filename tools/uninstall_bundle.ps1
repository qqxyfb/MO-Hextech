[CmdletBinding()]
param(
    [string]$Game = ''
)
$ErrorActionPreference = 'Stop'

if (!$Game) {
    $Game = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
}
if (Test-Path -LiteralPath $Game) {
    $Game = (Resolve-Path -LiteralPath $Game).Path
} else {
    throw "Game directory does not exist: $Game"
}

if (Get-Process gamemd,MentalOmegaClient,clientdx,clientogl,clientxna,Syringe,SyringeEx,MO-Hextech-Play,HEX.LauncherInjector -ErrorAction SilentlyContinue) {
    throw 'Close Mental Omega and the client first.'
}

# Exact whitelist of files added by the zero-overwrite bundle. Never touches official MO files.
$files = @(
    'HEXCore.syx',
    'HEXCore.ini',
    'HEXCore.mix',
    'MOExperience.syx',
    'MOExperience.ini',
    'MOExperienceResources\en-US.ini',
    'MOExperienceResources\zh-CN.ini',
    'SyringeEx.exe',
    'MO-Hextech\Audio\appear_all.wav',
    'MO-Hextech\Audio\appear_notify.wav',
    'MO-Hextech\Audio\select_common.wav',
    'MO-Hextech\Audio\select_rare.wav',
    'MO-Hextech\Audio\select_epic.wav',
    'MO-Hextech\Audio\select_prismatic.wav',
    'MO-Hextech\README.md',
    'MO-Hextech\LICENSE',
    'MO-Hextech\COPYING',
    'MO-Hextech\MOEE-version.txt',
    'MO-Hextech\SHA256SUMS',
    'MO-Hextech\SyringeEx\LICENSE',
    'MO-Hextech\SyringeEx\NOTICE.txt',
    'MO-Hextech\Bridge\HEX.SkirmishBridge.dll',
    'MO-Hextech\Bridge\0Harmony.dll',
    'MO-Hextech\Bridge\LICENSE-Harmony.txt',
    'MO-Hextech\Bridge\HEX.Bootstrap.x64.dll',
    'MO-Hextech\Bridge\HEX.LauncherInjector.exe',
    'MO-Hextech\Bridge\bridge.log',
    'MO-Hextech\Bridge\bootstrap.log',
    'MO-Hextech\tools\uninstall_bundle.ps1',
    'MO-Hextech-Play.exe'
)

# Complete the read-only preflight before deleting even the first file.
$definitions = Join-Path $Game 'Resources\ClientDefinitions.ini'
$launchers = @(foreach ($line in [IO.File]::ReadAllLines($definitions)) {
    if ($line -match '^\s*GameLauncherExecutableName\s*=\s*([^;]*)') {
        $Matches[1].Trim().Trim('"')
    }
})
if ($launchers.Count -ne 1 -or $launchers[0] -ne 'Syringe.exe') {
    throw 'Cannot confirm vanilla launcher. Check Resources\ClientDefinitions.ini before removing SyringeEx.exe. Nothing removed.'
}

function Get-BundleDigest([string]$Path) {
    $sha = [Security.Cryptography.SHA256]::Create()
    try {
        $stream = [IO.File]::OpenRead($Path)
        try { return [BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-', '') }
        finally { $stream.Dispose() }
    } finally { $sha.Dispose() }
}

function Assert-BundlePath([string]$Relative) {
    $current = $Game
    foreach ($part in $Relative.Split('\')) {
        $current = Join-Path $current $part
        if ((Test-Path -LiteralPath $current) -and
            ((Get-Item -LiteralPath $current -Force).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw "Refusing linked bundle path: $current"
        }
    }
}
$manifest = 'MO-Hextech\SHA256SUMS'
$uninstaller = 'MO-Hextech-Uninstall.cmd'
$logs = @('MO-Hextech\Bridge\bridge.log','MO-Hextech\Bridge\bootstrap.log')
$payload = @($files + $uninstaller | Where-Object { $_ -ne $manifest -and $_ -notin $logs })
foreach ($rel in ($files + $uninstaller)) { Assert-BundlePath $rel }
$hashes = @{}
foreach ($line in [IO.File]::ReadAllLines((Join-Path $Game $manifest))) {
    if ($line -notmatch '^([0-9a-f]{64})  (.+)$') { throw 'Invalid SHA256SUMS line.' }
    $name = $Matches[2].Replace('/','\')
    if ($name -notin $payload -or $hashes.ContainsKey($name)) { throw "Unexpected manifest path: $name" }
    $hashes[$name] = $Matches[1]
}
if ($hashes.Count -ne $payload.Count) { throw 'Incomplete SHA256SUMS. Nothing removed.' }
foreach ($rel in $payload) {
    $full = Join-Path $Game $rel
    if (!(Test-Path -LiteralPath $full)) { continue }
    if (!(Test-Path -LiteralPath $full -PathType Leaf) -or
        (Get-BundleDigest $full) -ne $hashes[$rel]) {
        throw "Changed file: $rel. Back it up and check this installation. Nothing removed."
    }
}

$removed = 0
foreach ($rel in $files) {
    $full = Join-Path $Game $rel
    if (Test-Path -LiteralPath $full -PathType Leaf) {
        Remove-Item -LiteralPath $full -Force
        $removed++
        Write-Output "Removed $rel"
    }
}

# Zero-overwrite package never modifies official files, so no backup restore step is needed.

# Remove only empty directories; never recursively delete folders containing other user files.
$dirs = @(
    'MO-Hextech\Audio',
    'MO-Hextech\Bridge',
    'MO-Hextech\tools',
    'MO-Hextech\SyringeEx',
    'MOExperienceResources',
    'MO-Hextech'
)
foreach ($rel in $dirs) {
    $full = Join-Path $Game $rel
    if (-not (Test-Path -LiteralPath $full -PathType Container)) { continue }
    if ((Get-Item -LiteralPath $full).Attributes -band [IO.FileAttributes]::ReparsePoint) {
        Write-Output "Kept linked directory: $rel"
        continue
    }
    # Clean empty child directories inside MO-Hextech (non-recursive per directory, bottom-up safe list)
    $remaining = @(Get-ChildItem -LiteralPath $full -Force)
    if ($remaining.Count -eq 0) {
        Remove-Item -LiteralPath $full -Force
        Write-Output "Removed empty directory: $rel"
    } else {
        Write-Output "Kept non-empty directory (contains other files): $rel"
    }
}

Write-Output "Uninstall complete. Removed $removed package files. Official MO files were not touched."
