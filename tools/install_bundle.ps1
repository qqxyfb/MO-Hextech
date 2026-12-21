[CmdletBinding(DefaultParameterSetName='Install')]
param(
    [Parameter(Mandatory)] [string]$Game,
    [Parameter(ParameterSetName='Install')] [string]$Artifacts,
    [Parameter(Mandatory,ParameterSetName='Restore')] [string]$Restore
)
$ErrorActionPreference='Stop'
$Game=(Resolve-Path -LiteralPath $Game).Path
if (Get-Process gamemd,MentalOmegaClient,clientdx,clientogl,clientxna,Syringe,SyringeEx -ErrorAction SilentlyContinue) {
    throw 'Close Mental Omega and the client first.'
}
if (!(Test-Path -LiteralPath "$Game\gamemd.exe" -PathType Leaf)) { throw 'Expected a Mental Omega folder.' }
$client='Resources\ClientDefinitions.ini'
$names=@('HEXCore.dll','HEXCore.ini','HEXCore.mix','MOExperience.dll','MOExperience.ini',
    'MOExperienceResources\zh-CN.ini','MOExperienceResources\en-US.ini',
    $client,'MO-Hextech\Audio\select_common.wav','MO-Hextech\Audio\select_rare.wav','MO-Hextech\Audio\select_epic.wav','MO-Hextech\Audio\select_prismatic.wav','MO-Hextech\Audio\appear_all.wav','MO-Hextech\Audio\appear_notify.wav')
function Get-BundleHash($path) {
    if (Test-Path -LiteralPath $path -PathType Leaf) { return (Get-FileHash -LiteralPath $path).Hash }
    return '-'
}
function Set-BundleFile($path,$source,$before,$after) {
    if ((Get-BundleHash $path) -ne $before) { throw "File changed: $path" }
    if ($after -eq '-') { Remove-Item -LiteralPath $path; return }
    [IO.Directory]::CreateDirectory((Split-Path -Parent $path)) | Out-Null
    $tmp="$path.$([guid]::NewGuid()).tmp"
    try {
        Copy-Item -LiteralPath $source -Destination $tmp
        if ((Get-BundleHash $tmp) -ne $after) { throw "Staging hash mismatch: $path" }
        if ($before -eq '-') { [IO.File]::Move($tmp,$path) }
        else { [IO.File]::Replace($tmp,$path,"$tmp.old") }
    } finally {
        foreach ($file in $tmp,"$tmp.old") {
            if (Test-Path -LiteralPath $file) { Remove-Item -LiteralPath $file }
        }
    }
}
foreach ($item in $names+@('Resources','MOExperienceResources','MO-Hextech','MO-Hextech\Audio')) {
    if ((Test-Path -LiteralPath "$Game\$item") -and
        ((Get-Item -LiteralPath "$Game\$item").Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Check linked path: $item"
    }
}
if ($Restore) {
    $backup=(Resolve-Path -LiteralPath $Restore).Path
    $rows=@(Import-Csv -LiteralPath "$backup\bundle.csv")
    if ($rows.Count -ne $names.Count -or ($rows.Name -join '|') -ne ($names -join '|')) { throw 'Invalid backup manifest.' }
    foreach ($row in $rows) {
        if ($row.Game -ne $Game) { throw 'Backup belongs to a different directory.' }
        if ($row.Original -eq $row.Installed) { continue }
        $hash=Get-BundleHash "$Game\$($row.Name)"
        if ($hash -ne $row.Installed -and $hash -ne $row.Original) { throw "Review newer file: $($row.Name)" }
        if ((Get-BundleHash "$backup\$($row.Name)") -ne $row.Original) { throw "Invalid backup: $($row.Name)" }
    }
    foreach ($row in $rows) {
        $path="$Game\$($row.Name)"
        if ($row.Original -eq $row.Installed -or (Get-BundleHash $path) -eq $row.Original) { continue }
        Set-BundleFile $path "$backup\$($row.Name)" $row.Installed $row.Original
        if ((Get-BundleHash $path) -ne $row.Original) { throw "Restore failed: $path" }
        Write-Output "Restored $path"
    }
    return
}
if (!$Artifacts) { $Artifacts=Join-Path $PSScriptRoot 'files' }
$Artifacts=(Resolve-Path -LiteralPath $Artifacts).Path
if (!(Test-Path -LiteralPath "$Game\SyringeEx.exe" -PathType Leaf)) { throw 'Missing SyringeEx.exe in game folder. Installation stopped before any changes. Do not copy files manually. See README.md.' }
foreach ($name in $names) {
    if ($name -eq $client) { continue }
    if (Test-Path -LiteralPath "$Artifacts\$name" -PathType Leaf) { continue }
    if ($name -like 'MOExperience*' -and (Test-Path -LiteralPath "$Game\$name" -PathType Leaf)) { continue }
    throw "Missing $name"
}
# Preserve unrelated bytes, comments, line endings and encoding.
$encoding=[Text.Encoding]::GetEncoding(28591)
$ini=$encoding.GetString([IO.File]::ReadAllBytes("$Game\$client"))
$launcher='GameLauncherExecutableName=SyringeEx.exe'
$ini=$ini -creplace '(?m)^GameLauncherExecutableName=Syringe\.exe(?=\r?$)',$launcher
$affinity=[regex]::Match($ini,'(?m)^ExtraCommandLineParams=(?: -CD -SPEEDCONTROL -LOG -AFFINITY:(\d+)| --args="-SPAWN -CD -SPEEDCONTROL -LOG -AFFINITY:(\d+)" --nodetach)(?=\r?$)')
if (!$affinity.Success) { throw 'Custom launcher arguments. Review docs/20_项目架构说明.md before installing.' }
$mask=if ($affinity.Groups[1].Success) { $affinity.Groups[1].Value } else { $affinity.Groups[2].Value }
$flags='ExtraCommandLineParams= --args="-SPAWN -CD -SPEEDCONTROL -LOG -AFFINITY:'+$mask+'" --nodetach'
if (($ini -split '\r?\n') -cnotcontains $launcher -or ($ini -split '\r?\n') -cnotcontains $flags) {
    throw 'Custom launcher arguments. Review docs/20_项目架构说明.md before installing.'
}
$backup=Join-Path (Split-Path -Parent $Game) ('MO-Hextech-backups\'+(Get-Date -Format 'yyyyMMdd-HHmmss-fff'))
New-Item -ItemType Directory -Path $backup | Out-Null
Copy-Item -LiteralPath $PSCommandPath -Destination $backup
[IO.File]::WriteAllBytes("$backup\launcher.new",$encoding.GetBytes($ini))
$sources=@{}
$rows=foreach ($name in $names) {
    $path="$Game\$name"
    $before=Get-BundleHash $path
    if ($before -ne '-') {
        [IO.Directory]::CreateDirectory((Split-Path -Parent "$backup\$name")) | Out-Null
        Copy-Item -LiteralPath $path -Destination "$backup\$name"
        if ((Get-BundleHash "$backup\$name") -ne $before) { throw "Invalid backup: $name" }
    }
    $sources[$name]=if ($name -eq $client) { "$backup\launcher.new" }
        elseif ($before -ne '-' -and $name -like 'MOExperience*' -and !(Test-Path -LiteralPath "$Artifacts\$name" -PathType Leaf)) { $path }
        elseif ($name -eq 'HEXCore.ini' -and $before -eq '3C2B0E6C81CBC5211D69B3AB206A9569238710CC1779D9BCE12DCEDA3DD262D8' -and
            (Get-BundleHash "$Artifacts\$name") -eq 'DC20CC01248FD65D346857AA8012D2369316DADE465A0490EA5D82D97F079CCC') { "$Artifacts\$name" }
        elseif ($before -ne '-' -and $name -in 'HEXCore.ini','MOExperience.ini') { $path }
        else { "$Artifacts\$name" }
    [pscustomobject]@{Game=$Game;Name=$name;Original=$before;Installed=Get-BundleHash $sources[$name]}
}
$rows | Export-Csv -LiteralPath "$backup\bundle.csv" -NoTypeInformation -Encoding UTF8
Write-Output "Backup: $backup"
try {
    foreach ($row in $rows) {
        if ($row.Original -eq $row.Installed) { continue }
        $path="$Game\$($row.Name)"
        Set-BundleFile $path $sources[$row.Name] $row.Original $row.Installed
        if ((Get-BundleHash $path) -ne $row.Installed) { throw "Install failed: $path" }
        Write-Output "Installed $path"
    }
} catch {
    & $PSCommandPath -Game $Game -Restore $backup
    throw
}









