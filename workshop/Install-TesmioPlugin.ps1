param(
    [string]$GameRoot,
    [switch]$NonInteractive
)

$ErrorActionPreference = 'Stop'

function Find-TesmioLoader {
    param([string]$Root)

    foreach ($relativePath in @('tesmioloader\build', 'tesmioloader', 'build', '.')) {
        $folder = Join-Path $Root $relativePath
        if ((Test-Path -LiteralPath (Join-Path $folder 'tesmioloader.dll') -PathType Leaf) -and
            (Test-Path -LiteralPath (Join-Path $folder 'tesmioloader.ini') -PathType Leaf)) {
            (Get-Item -LiteralPath $folder).FullName
        }
    }
}

function Find-SteamGames {
    $libraries = @()
    # A Workshop item can be in a different library from the game.
    $item = Get-Item -LiteralPath $PSScriptRoot
    while ($item.Parent -and $item.Name -ne 'steamapps') {
        $item = $item.Parent
    }
    if ($item.Name -eq 'steamapps' -and $item.Parent) {
        $libraries += $item.Parent.FullName
    }

    $steam = Get-ItemProperty -LiteralPath 'HKCU:\Software\Valve\Steam' -ErrorAction SilentlyContinue
    if ($steam.SteamPath) {
        $libraries += $steam.SteamPath
        $manifest = Join-Path $steam.SteamPath 'steamapps\libraryfolders.vdf'
        if (Test-Path -LiteralPath $manifest -PathType Leaf) {
            $contents = Get-Content -LiteralPath $manifest -Raw
            foreach ($match in [regex]::Matches($contents, '"path"\s+"([^"]+)"')) {
                $libraries += $match.Groups[1].Value.Replace('\\', '\')
            }
        }
    }

    foreach ($library in ($libraries | Select-Object -Unique)) {
        $game = Join-Path $library 'steamapps\common\SovietRepublic'
        if (Test-Path -LiteralPath (Join-Path $game 'SOVIET64.exe') -PathType Leaf) {
            $game
        }
    }
}

try {
    $dllName = 'AdvancedMapGenerator.dll'
    $source = Join-Path $PSScriptRoot "plugins\$dllName"
    if (-not (Test-Path -LiteralPath $source -PathType Leaf)) {
        throw "The package is missing plugins\$dllName. Get a complete copy of the COMRADE package."
    }

    if (-not $GameRoot) {
        $loaders = @(Find-SteamGames | ForEach-Object { Find-TesmioLoader $_ } | Sort-Object -Unique)
        if ($loaders.Count -eq 1) {
            $GameRoot = $loaders[0]
        } elseif (-not $NonInteractive) {
            if ($loaders.Count -gt 1) {
                Write-Host 'More than one TesmioLoader folder is available.'
                $loaders | ForEach-Object { Write-Host $_ }
            }
            $GameRoot = (Read-Host 'Enter the game folder or the TesmioLoader folder').Trim().Trim('"')
        }
    }

    if (-not $GameRoot -or -not (Test-Path -LiteralPath $GameRoot -PathType Container)) {
        throw 'Select an installed TesmioLoader folder. Use -GameRoot to specify the folder when you run this script.'
    }
    $loaders = @(Find-TesmioLoader (Get-Item -LiteralPath $GameRoot).FullName)
    if ($loaders.Count -ne 1) {
        throw 'Specify the exact folder that contains tesmioloader.dll and tesmioloader.ini.'
    }

    $plugins = Join-Path $loaders[0] 'plugins'
    [void][IO.Directory]::CreateDirectory($plugins)
    $destination = Join-Path $plugins $dllName
    $temporary = Join-Path $plugins ([IO.Path]::GetRandomFileName())
    try {
        [IO.File]::Copy($source, $temporary)
        if ([IO.File]::Exists($destination)) {
            # Publish the complete DLL in one operation when updating.
            [IO.File]::Replace($temporary, $destination, [NullString]::Value)
        } else {
            [IO.File]::Move($temporary, $destination)
        }
    } finally {
        [IO.File]::Delete($temporary)
    }

    Write-Host "COMRADE is installed in $plugins"
    Write-Host 'Start the game through TesmioLoader.'
    exit 0
} catch {
    Write-Host 'COMRADE installation failed.' -ForegroundColor Red
    Write-Host $_.Exception.Message -ForegroundColor Red
    exit 1
}
