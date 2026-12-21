param(
    [ValidateSet('Both','Hex','Moee')] [string]$Mode='Both',
    [ValidateSet('Focus','Full','Training','Health','Upgrade','Salvage','Factory','Combat','Industry','Economy','Supply','Tech','Flight','License','March')] [string]$Pool='Focus',
    [ValidatePattern('^[a-zA-Z0-9_-]+$')] [string]$Build='release',
    [switch]$Defense90,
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
        throw 'An isolated game copy with .hex-isolated is required. See docs/20_项目架构说明.md.'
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
    if ($Mode -ne 'Hex' -and (Test-Path -LiteralPath "$art\MOExperience.dll")) {
        Copy-Item -LiteralPath "$qa\MOExperience.dll" -Destination $prior.FullName
        Copy-Item -LiteralPath "$art\MOExperience.dll" -Destination $qa
        'displayV1=1' | Set-Content "$run\display.txt"
    }
    Get-SessionFiles | Move-Item -Destination $prior.FullName
    if ($Mode -ne 'Moee') {
        $modules+=' -i=HEXCore.dll'
        foreach ($file in 'HEXCore.dll','HEXCore.mix') { Copy-Item -LiteralPath "$art\$file" -Destination $qa }
        [IO.Directory]::CreateDirectory("$qa\MO-Hextech\Audio") | Out-Null
        Copy-Item "$art\MO-Hextech\Audio\*.wav" "$qa\MO-Hextech\Audio"
        $config=[IO.File]::ReadAllText("$art\HEXCore.ini")
        if ($Pool -ne 'Full') {
            $ids=if ($Pool -eq 'Focus') { 'INT_01','PRO_02','SPC_10' } elseif ($Pool -eq 'Health') {
                'UNI_06','UNI_08','PRO_02'
            } elseif ($Pool -eq 'Economy') {
                'ECO_01','ECO_02','UNI_06','ECO_10','STR_05'
            } elseif ($Pool -eq 'Supply') {
                'ECO_02','UNI_06','UNI_08','ECO_11','PRO_11'
            } elseif ($Pool -eq 'Tech') {
                'TEC_02','UNI_09','UNI_03','TEC_10','PRO_10','STR_06'
            } elseif ($Pool -eq 'Flight') {
                'UNI_07','UNI_06','UNI_08','AIR_10','STR_19'
            } elseif ($Pool -eq 'License') {
                'INT_01','DRF_01','UNI_06','STR_10','STR_11','STR_17'
            } elseif ($Pool -eq 'March') {
                'ECO_04','UNI_06','UNI_08','ARM_10','STR_07'
            } elseif ($Pool -eq 'Combat') {
                'UNI_01','UNI_02','UNI_07','UNI_10','UNI_12','AIR_10','STR_02','UNI_06','UNI_08','ECO_03'
            } elseif ($Pool -eq 'Industry') {
                'PRO_04','UNI_07','ECO_03','ARM_11','AIR_10','STR_14','STR_03','STR_02','ECO_04'
            } elseif ($Pool -eq 'Factory') {
                'PRO_01','ECO_12','UNI_05','TAC_10','STR_08'
            } elseif ($Pool -eq 'Upgrade') {
                'UNI_09','UNI_05','DRF_01','DRF_10','DRF_11','DRF_12','STR_15','STR_18','STR_21'
            } elseif ($Pool -eq 'Salvage') {
                'ECO_04','ECO_05','UNI_05','UNI_11','GAM_11','TAC_10','STR_13'
            } else { 'PRO_03','UNI_07','ECO_03','INF_10' }
            $cards=[regex]::Matches($config,'(?ms)^\[HX_U_('+($ids -join '|')+')\].*?(?=^\[|\z)')
            if ($cards.Count -ne $ids.Count) { throw "$Pool cards missing" }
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
    $oldStress=$env:HEX_QA_DEFENSE90
    try {
        $env:HEX_TRACE='1'
        $env:HEX_QA_DEFENSE90=if ($Defense90) {'1'} else {'0'}
        if ($Defense90) { 'defense90=1' | Add-Content "$run\modules.txt" }
        $launch=Start-Process -FilePath "$qa\SyringeEx.exe" -WorkingDirectory $qa -WindowStyle Hidden -PassThru -ArgumentList "gamemd.exe $modules --args=-SPAWN -LOG -CD --nodetach"
        $launch.WaitForExit()
    } finally {
        $env:HEX_TRACE=$oldTrace
        $env:HEX_QA_DEFENSE90=$oldStress
        Get-SessionFiles | Copy-Item -Destination $run
    }
    return $run
}
if ($Defense90 -and ($Mode -eq 'Moee' -or $Pool -eq 'Training' -or $Review -or $PrepareOnly)) { throw 'Defense90 requires a live HEX session.' }
if ($Review) {
    if ($Review -notmatch '^\d{8}-\d{6}-\d{3}-(Both|Hex|Moee)-(Full|Focus|Training|Health|Upgrade|Salvage|Factory|Combat|Industry|Economy|Supply|Tech|Flight|License|March)$') { throw 'Expected a session folder name' }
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
        Select-String -LiteralPath "$run\$file" -Pattern 'Exception \(Code:|Done with exit code|MOExperience .+ start|HEXCore: (display |power |factory |kill |loss |repair |qa |tooltip |fast-step |notice |veteran |health |visibility |panel .*collection=1|panel .*input=board-|runtime profile|match active|match disabled|pick |cmd frame|applied |commit |buildtime |production .* stage=54 rate=0 |adapter error|reject|advance rejected|frames |paused |resumed |recon frame|fact .* deployed )' |
            ForEach-Object { $_.Line } | Add-Content $summary
    }
}
$failed=!(Select-String -LiteralPath $summary -SimpleMatch 'Done with exit code 0 (0)' -Quiet)
if ($Mode -ne 'Hex' -and !(Select-String -LiteralPath $summary -Pattern 'MOExperience .+ start' -Quiet)) { $failed=$true }
if ($Mode -ne 'Moee') {
    if ($Mode -eq 'Both' -and !(Select-String -LiteralPath $summary -SimpleMatch 'moee=1' -Quiet)) { $failed=$true }
    if ($Mode -eq 'Both' -and (Test-Path "$run\display.txt")) {
        if (!(Select-String -LiteralPath $summary -SimpleMatch 'moee=1 displayV1=1' -Quiet)) { $failed=$true }
        if ($run -like '*-Health' -and !(Select-String -LiteralPath $summary -SimpleMatch 'display health id=' -Quiet)) {
            'REVIEW: no health callback. Pick a health card and select a matching unit.' | Add-Content $summary
            $failed=$true
        }
    }
    if (Select-String -LiteralPath $summary -Pattern 'HEXCore: (reject|advance rejected|match disabled|adapter error|cmd frame=.*result=(?!Ok))' -Quiet) {
        'REVIEW: rejected or failed commands. Replay checks core state only.' | Add-Content $summary
        $failed=$true
    }
    if (Select-String -LiteralPath $summary -Pattern '^defense90=1$' -Quiet) {
        # Replay verifies commands and card state. This check needs actual factory samples.
        $minimum=if(Select-String -LiteralPath $summary -SimpleMatch "override=1000 minimum=1" -Quiet){1}else{54}
        $starts=@{}
        $picked=$false
        $checked=0
        foreach ($line in Get-Content -LiteralPath "$run\HEXCore.log") {
            if ($line -match 'match active') { $starts=@{}; $picked=$false }
            if ($line -match 'pick id=HX_U_PRO_02 result=Ok') { $picked=$true }
            if ($line -match 'production frame=(\d+) type=(\S+) id=(\d+) stage=0 rate=(\d+) .* defense=1 ') {
                $starts[$Matches[3]]=@{Type=$Matches[2]; Rate=[int]$Matches[4]; Active=$picked; Variable=$false}
            }
            if ($line -match 'production frame=\d+ type=\S+ id=(\d+) stage=(\d+) rate=(\d+) ' -and [int]$Matches[2] -lt 54) {
                $partial=$starts[$Matches[1]]
                if ($partial -and ($partial.Rate -ne [int]$Matches[3] -or $partial.Active -ne $picked -or $line -match 'suspended=1|hold=1')) {
                    $partial.Variable=$true
                }
            }
            if ($line -match 'fast-step .* walletDelta=(-?\d+) paid=(-?\d+) balance=(-?\d+)') {
                if ($Matches[1] -ne $Matches[2] -or [int]$Matches[3] -lt 0) {
                    $failed=$true
                    "REVIEW: unexpected charge $line" | Add-Content $summary
                }
            }
            if ($line -notmatch 'production frame=\d+ type=\S+ id=(\d+) stage=54 rate=0 elapsed=(\d+) ') { continue }
            $order=$starts[$Matches[1]]
            if (!$order) { continue }
            $elapsed=[int]$Matches[2]
            $starts.Remove($Matches[1])
            if ($order.Variable) {
                "REVIEW: power, hold or selection changed during $($order.Type), elapsed=$elapsed" | Add-Content $summary
                continue
            }
            $base=54*$order.Rate
            $expected=if ($order.Active) { [Math]::Max($minimum,[int][Math]::Floor($base/10.0+0.5)) } else { $base }
            "Defense90 type=$($order.Type) selected=$($order.Active) base=$base expected=$expected actual=$elapsed" | Add-Content $summary
            if ($order.Active -and $order.Rate -gt 1) {
                $checked++
                if ($expected -ne $elapsed) { $failed=$true; 'REVIEW: check power, holds and production timers.' | Add-Content $summary }
            }
        }
        if (!$checked -or !(Select-String -LiteralPath $summary -SimpleMatch 'qa defense override=1000' -Quiet)) {
            $failed=$true
            'REVIEW: no completed accelerated defense order or missing test override.' | Add-Content $summary
        }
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
