param([Parameter(Mandatory)] [string]$Artifacts)
$ErrorActionPreference='Stop'
$root=Join-Path $PSScriptRoot ('..\build\install-tests\'+[guid]::NewGuid())
New-Item -ItemType Directory -Path "$root\package" | Out-Null
$install=Join-Path $root 'package\install_bundle.ps1'
Copy-Item -LiteralPath "$PSScriptRoot\..\tools\install_bundle.ps1" -Destination $install
Copy-Item -LiteralPath $Artifacts -Destination "$root\package\files" -Recurse
$game=Join-Path $root 'Mock Game'
$ini="$game\Resources\ClientDefinitions.ini"
$original="GameLauncherExecutableName=Syringe.exe`r`nExtraCommandLineParams= -CD -SPEEDCONTROL -LOG -AFFINITY:4095`r`n"
New-Item -ItemType Directory -Path "$game\Resources" | Out-Null
New-Item -ItemType File -Path "$game\gamemd.exe","$game\SyringeEx.exe" | Out-Null
[IO.File]::WriteAllText($ini,$original)
foreach ($mode in 'New','Update') {
    if ($mode -eq 'Update') {
        foreach ($file in 'HEXCore.dll','MOExperience.dll','HEXCore.ini','MOExperience.ini') {
            [IO.File]::WriteAllText("$game\$file","existing $file")
        }
    }
    $output=& $install -Game $game
    $backup=$output[0].Substring('Backup: '.Length)
    if ([IO.File]::ReadAllText($ini) -notmatch 'SyringeEx.exe') { throw 'Launcher setup' }
    foreach ($file in 'HEXCore.dll','MOExperience.dll','HEXCore.mix','MOExperienceResources\zh-CN.ini','MOExperienceResources\en-US.ini') {
        if ((Get-FileHash "$game\$file").Hash -ne (Get-FileHash "$Artifacts\$file").Hash) { throw "Install $file" }
    }
    if ($mode -eq 'Update') {
        foreach ($file in 'HEXCore.ini','MOExperience.ini') {
            if ([IO.File]::ReadAllText("$game\$file") -ne "existing $file") { throw "Overwritten $file" }
        }
        $file="$game\MOExperience.dll"
        [IO.File]::WriteAllText($file,'later version')
        $blocked=$false
        try { & $install -Game $game -Restore $backup } catch { $blocked=$_.Exception.Message -like 'Review newer file:*' }
        if (!$blocked) { throw 'Unknown version must block restore' }
        Copy-Item -LiteralPath "$Artifacts\MOExperience.dll" -Destination $file
    }
    & $install -Game $game -Restore $backup | Out-Null
    & $install -Game $game -Restore $backup | Out-Null
    if ([IO.File]::ReadAllText($ini) -cne $original) { throw 'Launcher restore' }
    foreach ($file in 'HEXCore.dll','MOExperience.dll','HEXCore.ini','MOExperience.ini') {
        if ($mode -eq 'New' -and (Test-Path "$game\$file")) { throw "Leftover $file" }
        if ($mode -eq 'Update' -and [IO.File]::ReadAllText("$game\$file") -ne "existing $file") { throw "Restore $file" }
    }
    Write-Output "PASS $mode and restore"
}
