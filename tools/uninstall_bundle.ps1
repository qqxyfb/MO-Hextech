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

if (Get-Process gamemd,MentalOmegaClient,clientdx,clientogl,clientxna,Syringe,SyringeEx -ErrorAction SilentlyContinue) {
    throw 'Close Mental Omega and the client first.'
}

# Exact whitelist of files added by the zero-overwrite bundle. Never touches official MO files.
$files = @(
    'MO-Hextech\Runtime\HEXCore.dll',
    'HEXCore.ini',
    'HEXCore.mix',
    'MO-Hextech\Runtime\MOExperience.dll',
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
    'MO-Hextech-Play.cmd'
)

$rootPrefix = $Game.TrimEnd('\') + '\'
$removed = 0
foreach ($rel in $files) {
    $full = Join-Path $Game $rel
    if (-not (Test-Path -LiteralPath $full)) { continue }
    $resolved = (Resolve-Path -LiteralPath $full).Path
    if (-not $resolved.StartsWith($rootPrefix, [StringComparison]::OrdinalIgnoreCase)) {
        throw "Path escapes game directory: $rel"
    }
    if ((Get-Item -LiteralPath $resolved).Attributes -band [IO.FileAttributes]::ReparsePoint) {
        throw "Refusing to remove reparse point: $rel"
    }
    if (Test-Path -LiteralPath $resolved -PathType Leaf) {
        Remove-Item -LiteralPath $resolved -Force
        $removed++
        Write-Output "Removed $rel"
    }
}

# Zero-overwrite package never modifies official files, so no backup restore step is needed.

# Remove only empty directories; never recursively delete folders containing other user files.
$dirs = @(
    'MO-Hextech\Runtime',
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
