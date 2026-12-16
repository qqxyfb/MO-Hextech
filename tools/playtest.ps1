param(
    [ValidateSet('Both','Hex','Moee')] [string]$Mode='Both',
    [ValidateSet('Focus','Full')] [string]$Pool='Focus',
    [ValidatePattern('^[a-zA-Z0-9_-]+$')] [string]$Build='hx3f',
    [switch]$PrepareOnly,
    [string]$Review
)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$qa=Join-Path $env:TEMP 'MO-HX3-QA-172f9a1'
$art=Join-Path $root "build\$Build\artifacts\integrated"
$replay=Join-Path $root 'build\hex\hex_tests.exe'
function Start-IsolatedSession {
    if (!(Test-Path -LiteralPath "$qa\.hex-isolated") -or
        ((Get-Item -LiteralPath $qa).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw 'An isolated game copy with .hex-isolated is required. See docs/25.'
    }
    if (Get-Process -Name gamemd,SyringeEx -ErrorAction SilentlyContinue) { throw 'Close the previous match first.' }
    $modules='-i=Ares.dll -i=cncnet5.dll -i=cncnet5mo.dll'
    $files=@('gamemd.exe','SyringeEx.exe','spawn.ini','spawnmap.ini','Ares.dll','cncnet5.dll','cncnet5mo.dll')
    if ($Mode -ne 'Hex') {
        $modules+=' -i=MOExperience.dll'
        $files+='MOExperience.dll','MOExperience.ini','MOExperienceResources'
    }
    foreach ($file in $files) {
        if (!(Test-Path -LiteralPath "$qa\$file")) { throw "Missing $file" }
    }
    if (!(Select-String -LiteralPath "$qa\spawn.ini" -Pattern '^PlayerCount=1\s*$' -Quiet) -or
        (Select-String -LiteralPath "$qa\spawn.ini" -Pattern '^\[Other\d+\]' -Quiet)) { throw 'Offline map required.' }
    $run=Join-Path $root ('build\evidence\'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff')+"-$Mode-$Pool")
    $prior=New-Item -ItemType Directory -Path "$run\previous"
    function Get-SessionFiles {
        Get-ChildItem -LiteralPath $qa -File | Where-Object Name -Match '^(HEXCore\.log|HEXCore-HX3(-\d+-\d+)?\.facts|syringe\.log|MOExperience\.log)$'
    }
    Get-SessionFiles | Move-Item -Destination $prior.FullName
    if ($Mode -ne 'Moee') {
        $modules+=' -i=HEXCore.dll'
        foreach ($file in 'HEXCore.dll','HEXCore.mix') { Copy-Item -LiteralPath "$art\$file" -Destination $qa }
        $config=[IO.File]::ReadAllText("$art\HEXCore.ini")
        if ($Pool -eq 'Focus') {
            $cards=[regex]::Matches($config,'(?ms)^\[HX_U_(INT_01|PRO_02|SPC_10)\].*?(?=^\[|\z)')
            if ($cards.Count -ne 3) { throw 'Focus cards missing' }
            $config=($cards | ForEach-Object { $_.Value.TrimEnd() }) -join "`r`n`r`n"
        }
        [IO.File]::WriteAllText("$qa\HEXCore.ini",$config,(New-Object Text.UTF8Encoding($false)))
        Copy-Item -LiteralPath "$qa\HEXCore.ini" -Destination $run
        $files+='HEXCore.dll','HEXCore.mix'
    }
    Copy-Item -LiteralPath "$qa\spawn.ini" -Destination $run
    $files | ForEach-Object { if (Test-Path -LiteralPath "$qa\$_" -PathType Leaf) {
        Get-FileHash -LiteralPath "$qa\$_" | Select-Object Hash,@{Name='File';Expression={Split-Path $_.Path -Leaf}}
    } } | Export-Csv "$run\files.csv"
    Write-Host "Session folder: $run"
    "modules=$modules" | Set-Content "$run\modules.txt"
    if ($PrepareOnly) { return $run }
    $oldTrace=$env:HEX_TRACE
    try {
        $env:HEX_TRACE='1'
        $launch=Start-Process -FilePath "$qa\SyringeEx.exe" -WorkingDirectory $qa -WindowStyle Hidden -PassThru -ArgumentList "gamemd.exe $modules --args=-SPAWN -LOG -CD --nodetach"
        $launch.WaitForExit()
    } finally {
        $env:HEX_TRACE=$oldTrace
        Get-SessionFiles | Copy-Item -Destination $run
    }
    return $run
}
if ($Review) {
    if ($Review -notmatch '^\d{8}-\d{6}-\d{3}-(Both|Hex|Moee)-(Full|Focus)$') { throw 'Expected a session folder name' }
    $Mode=$Matches[1]
    $run=Join-Path $root "build\evidence\$Review"
} else {
    $run=Start-IsolatedSession
    if ($PrepareOnly) { return }
}
$summary="$run\summary.txt"
"mode=$Mode" | Set-Content $summary
if (Test-Path "$run\modules.txt") { Get-Content "$run\modules.txt" | Add-Content $summary }
foreach ($file in 'syringe.log','MOExperience.log','HEXCore.log') {
    if (Test-Path -LiteralPath "$run\$file") {
        Select-String -LiteralPath "$run\$file" -Pattern 'Exception \(Code:|Done with exit code|MOExperience .+ start|HEXCore: (visibility |panel .*collection=1|runtime profile|match active|match disabled|pick |cmd frame|applied |commit |buildtime |production .* stage=54 rate=0 |adapter error|reject|advance rejected|frames |paused |resumed |recon frame|fact .* deployed )' |
            ForEach-Object { $_.Line } | Add-Content $summary
    }
}
$failed=!(Select-String -LiteralPath $summary -SimpleMatch 'Done with exit code 0 (0)' -Quiet)
if ($Mode -ne 'Hex' -and !(Select-String -LiteralPath $summary -Pattern 'MOExperience .+ start' -Quiet)) { $failed=$true }
if ($Mode -ne 'Moee') {
    if ($Mode -eq 'Both' -and !(Select-String -LiteralPath $summary -SimpleMatch 'moee=1' -Quiet)) { $failed=$true }
    if (Select-String -LiteralPath $summary -Pattern 'HEXCore: (reject|advance rejected|match disabled|adapter error|cmd frame=.*result=(?!Ok))' -Quiet) {
        'REVIEW: rejected or failed commands. Replay checks core state only.' | Add-Content $summary
        $failed=$true
    }
    $facts=@(Get-ChildItem -LiteralPath $run -Filter 'HEXCore-HX3-*.facts')
    if (!$facts.Count -or !(Select-String -LiteralPath $summary -SimpleMatch 'match active' -Quiet)) { $failed=$true }
    foreach ($record in $facts) {
        $record.Name | Add-Content $summary
        # Keep narrow argv paths ASCII even when the repo path contains a zero-width character.
        Push-Location -LiteralPath $run
        try { & $replay replayfacts HEXCore.ini $record.Name | Add-Content $summary }
        finally { Pop-Location }
        if ($LASTEXITCODE -ne 0) { $failed=$true; 'Replay failed' | Add-Content $summary }
    }
}
Get-Content $summary -Tail 10
if ($failed) { throw "Check session evidence: $run" }
