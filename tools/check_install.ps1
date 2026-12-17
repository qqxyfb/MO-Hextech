[CmdletBinding()]
param([Parameter(Mandatory)] [string]$Game)
$ErrorActionPreference='Stop'
$Game=(Resolve-Path -LiteralPath $Game).Path
if (!(Test-Path -LiteralPath "$Game\gamemd.exe" -PathType Leaf)) { throw 'Expected a Mental Omega folder.' }
$ini="$Game\Resources\ClientDefinitions.ini"
if (Test-Path -LiteralPath $ini) {
    $settings=@(Get-Content -LiteralPath $ini | Where-Object { $_ -match '^\s*(GameLauncherExecutableName|ExtraCommandLineParams)\s*=' })
    $settings
    if ($settings -cnotcontains 'GameLauncherExecutableName=SyringeEx.exe' -or
        -not ($settings | Where-Object { $_ -match '^ExtraCommandLineParams= --args="-SPAWN -CD -SPEEDCONTROL -LOG -AFFINITY:\d+" --nodetach$' })) {
        Write-Warning 'Launcher differs from tested settings. Check SyringeEx.exe and run install_bundle.ps1 with the client closed.'
    }
} else { Write-Warning 'Missing Resources\ClientDefinitions.ini' }
foreach ($name in 'SyringeEx.exe','gamemd.exe','Ares.dll','HEXCore.dll','HEXCore.ini','HEXCore.mix','MOExperience.dll','MOExperience.ini','MOExperienceResources\zh-CN.ini','MOExperienceResources\en-US.ini') {
    $file=Join-Path $Game $name
    if (!(Test-Path -LiteralPath $file -PathType Leaf)) { Write-Warning "Missing $name"; continue }
    $hash=(Get-FileHash -LiteralPath $file).Hash
    $ref=Join-Path $PSScriptRoot "files\$name"
    $state=''
    if (Test-Path -LiteralPath $ref -PathType Leaf) {
        $state=if ((Get-FileHash -LiteralPath $ref).Hash -eq $hash) {'matches bundle'} else {'differs from bundle'}
    }
    Write-Output "$name $hash $state"
}
foreach ($name in 'HEXCore.log','MOExperience.log','syringe.log','Client\client.log','HEXCore-HX3.facts') {
    $file=Get-Item -LiteralPath "$Game\$name" -ErrorAction SilentlyContinue
    if ($file) { Write-Output "$name $($file.LastWriteTime.ToString('s'))" }
}
if (Test-Path -LiteralPath "$Game\MOExperience.log") {
    Get-Content -LiteralPath "$Game\MOExperience.log" -Tail 120 | Where-Object { $_ -match '^CRASH: code=' } | Select-Object -Last 1
}
$latest=Get-ChildItem -LiteralPath "$Game\debug" -Directory -Filter 'snapshot-*' -ErrorAction SilentlyContinue |
    Sort-Object LastWriteTime -Descending | Select-Object -First 1
if ($latest) {
    foreach ($name in 'except.txt','debug.log') {
        if (Test-Path -LiteralPath "$($latest.FullName)\$name") { Write-Output "debug\$($latest.Name)\$name" }
    }
}
