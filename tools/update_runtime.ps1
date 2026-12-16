# Update an existing installation with compatible assets, or restore its DLL.
[CmdletBinding(DefaultParameterSetName='Update')]
param(
    [Parameter(Mandatory)] [string]$Game,
    [Parameter(Mandatory)] [string]$Backup,
    [Parameter(Mandatory,ParameterSetName='Update')] [string]$Artifacts,
    [Parameter(Mandatory,ParameterSetName='Restore')] [switch]$Restore
)
$ErrorActionPreference='Stop'
$Game=(Resolve-Path -LiteralPath $Game).Path
$Backup=(Resolve-Path -LiteralPath $Backup).Path
if (Get-Process -Name gamemd,MentalOmegaClient,clientdx,clientogl,clientxna,Syringe,SyringeEx -ErrorAction SilentlyContinue) {
    throw 'Close the game and client before replacing HEXCore.dll.'
}
if (!(Test-Path -LiteralPath "$Game\gamemd.exe" -PathType Leaf) -or $Game -eq $Backup) {
    throw 'Expected a game folder and a separate backup directory.'
}
function Get-HexHash([string]$Path) {
    (Get-FileHash -Algorithm SHA256 -LiteralPath $Path).Hash
}
$manifest="$Backup\original.csv"
$receipt="$Backup\installed.csv"
$names='HEXCore.dll','HEXCore.mix','HEXCore.ini'
if (!$Restore -and !(Test-Path -LiteralPath $manifest)) {
    $rows=foreach ($name in $names) {
        if (Test-Path -LiteralPath "$Backup\$name") { throw 'Choose an empty backup directory.' }
        Copy-Item -LiteralPath "$Game\$name" -Destination $Backup
        [pscustomobject]@{Name=$name; SHA256=Get-HexHash "$Game\$name"}
    }
    $rows | Export-Csv -LiteralPath $manifest -NoTypeInformation
}
$original=Import-Csv -LiteralPath $manifest
foreach ($name in $names) {
    $expected=($original | Where-Object Name -eq $name).SHA256
    if ($expected -ne (Get-HexHash "$Backup\$name")) { throw "Backup verification failed for $name" }
    if (!$Restore -and $expected -ne (Get-HexHash "$Game\$name")) { throw "Changed since backup: $name" }
    if (!$Restore -and $name -ne 'HEXCore.dll' -and $expected -ne (Get-HexHash "$Artifacts\$name")) {
        throw "Different $name. Use a matching release, or review the configuration manually."
    }
}
$target="$Game\HEXCore.dll"
$old=Get-HexHash $target
if ($Restore) {
    $source="$Backup\HEXCore.dll"
    if ($old -eq (Get-HexHash $source)) { Write-Output 'Already restored.'; return }
    if ($old -ne (Import-Csv -LiteralPath $receipt).SHA256) { throw 'Unexpected installed DLL, please check versions.' }
} else {
    $source="$Artifacts\HEXCore.dll"
}
$hash=Get-HexHash $source
$tmp="$target.$([guid]::NewGuid()).tmp"
$previous="$tmp.previous"
try {
    Copy-Item -LiteralPath $source -Destination $tmp
    if ((Get-HexHash $tmp) -ne $hash -or (Get-HexHash $target) -ne $old) { throw 'Staging verification failed.' }
    [IO.File]::Replace($tmp,$target,$previous)
    try {
        if ((Get-HexHash $target) -ne $hash) { throw 'Installation hash mismatch.' }
        if (!$Restore) {
            [pscustomobject]@{Name='HEXCore.dll';SHA256=$hash} | Export-Csv -LiteralPath $receipt -NoTypeInformation
        }
    } catch {
        [IO.File]::Replace($previous,$target,$tmp)
        throw
    }
    Remove-Item -LiteralPath $previous
    Write-Output "Verified $target SHA256=$hash"
} finally {
    if (Test-Path -LiteralPath $tmp) { Remove-Item -LiteralPath $tmp }
}
