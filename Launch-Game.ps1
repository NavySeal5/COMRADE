[CmdletBinding()]
param(
    [string]$GameDirectory = 'D:\SteamLibrary\steamapps\common\SovietRepublic',
    [string]$RuntimeDirectory = (Join-Path $PSScriptRoot 'build\tesmio-rugged-landforms')
)

$ErrorActionPreference = 'Stop'
$game = Join-Path $GameDirectory 'SOVIET64.exe'
$launcher = Join-Path $RuntimeDirectory 'tesmiolauncher.exe'
$loader = Join-Path $RuntimeDirectory 'tesmioloader.dll'
$config = Join-Path $RuntimeDirectory 'tesmioloader.ini'
$plugin = Join-Path $RuntimeDirectory 'plugins\AdvancedMapGenerator.dll'

foreach ($file in @($game, $launcher, $loader, $config, $plugin)) {
    if (-not (Test-Path -LiteralPath $file -PathType Leaf)) {
        throw "Required file is missing. Check the game and runtime paths. File: $file"
    }
}

$game = (Get-Item -LiteralPath $game).FullName
$launcher = (Get-Item -LiteralPath $launcher).FullName
$loader = (Get-Item -LiteralPath $loader).FullName

Push-Location -LiteralPath $RuntimeDirectory
try {
    & $launcher --game $game --dll $loader --nogui
    if ($LASTEXITCODE -ne 0) {
        throw "The Tesmio launcher returned exit code $LASTEXITCODE."
    }
}
finally {
    Pop-Location
}
