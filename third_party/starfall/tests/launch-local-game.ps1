param([Parameter(Mandatory)][string]$GameDirectory)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'lib/Common.ps1')

$directory = Assert-TestPath $GameDirectory (Join-Path $PSScriptRoot 'local')
$gamePath = Join-Path $directory 'gamemd.exe'
$launcherPath = Join-Path $directory 'Syringe.exe'

function Get-LocalGame {
    Get-Process -Name gamemd -ErrorAction SilentlyContinue |
        Where-Object { $_.Path -eq $gamePath } | Select-Object -First 1
}

function Show-LocalGame($Game) {
    try {
        $shell = New-Object -ComObject WScript.Shell
        if ($shell.AppActivate($Game.Id)) { return }
    } catch {
        Write-Verbose $_.Exception.Message
    }
    Write-Host 'The test game is running. Switch to Yuri''s Revenge with Alt+Tab.'
}

$lockPath = Assert-TestPath (Join-Path $directory '.launch.lock') $directory
try {
    $lock = [IO.File]::Open($lockPath, 'OpenOrCreate', 'ReadWrite', 'None')
} catch [IO.IOException] {
    Write-Host 'The test game is already starting.'
    exit 0
}

try {
    $game = Get-LocalGame
    if ($game -and $game.MainWindowHandle -ne 0) {
        Show-LocalGame $game
        exit 0
    }

    $launcher = Get-Process -Name Syringe -ErrorAction SilentlyContinue |
        Where-Object { $_.Path -eq $launcherPath } | Select-Object -First 1
    if (!$game -and !$launcher) {
        $required = 'gamemd.exe', 'Syringe.exe', 'Starfall.dll', 'Ares.dll', 'CnCNet-Spawner.dll', 'Phobos.dll', 'spawn.ini', 'spawnmap.ini'
        foreach ($name in $required) {
            if (!(Test-Path -LiteralPath (Join-Path $directory $name) -PathType Leaf)) {
                throw "Missing $name in $directory. Deploy the test environment before launching."
            }
        }
        $arguments = 'gamemd.exe -i=Starfall.dll -i=Ares.dll -i=CnCNet-Spawner.dll -i=Phobos.dll --args="-SPAWN -LOG -CD" --nodetach'
        $launcher = Start-Process -FilePath $launcherPath -ArgumentList $arguments -WorkingDirectory $directory -WindowStyle Normal -PassThru
    }

    for ($attempt = 0; $attempt -lt 30; $attempt++) {
        $game = Get-LocalGame
        if ($game -and $game.MainWindowHandle -ne 0) {
            Show-LocalGame $game
            exit 0
        }
        if (!$game -and $launcher -and $launcher.HasExited) {
            throw "Syringe exited with code $($launcher.ExitCode). See $directory\syringe.log."
        }
        Start-Sleep -Milliseconds 400
    }
    throw "No game window opened. See $directory\debug\debug.log and $directory\syringe.log."
} finally {
    $lock.Dispose()
}
