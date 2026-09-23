[CmdletBinding()]
param(
    [ValidateSet('opengl', 'vulkan', 'd3d12')]
    [string]$Renderer = 'opengl',
    [ValidateSet('16:9', '21:9')]
    [string]$GameAspect = '16:9',
    [string]$DepotRoot = 'D:/ProjectData/Research/PokemonColosseum',
    [switch]$Probe,
    [switch]$SkipBuild,
    [switch]$Detached
)

$ErrorActionPreference = 'Stop'
$projectRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
& (Join-Path $PSScriptRoot 'Attach-Autochess-Pokemon-Catalog.ps1')
$engineRoot = (Resolve-Path -LiteralPath (Join-Path $projectRoot '../../Phlosion/PhlosionEngine')).Path
$depotRoot = (Resolve-Path -LiteralPath $DepotRoot).Path
$engineBuild = Join-Path $engineRoot 'build-presentation'
$engineBin = Join-Path $engineBuild 'Debug'
$gameBuild = Join-Path $projectRoot 'build'
$autochessRoot = (Resolve-Path -LiteralPath (Join-Path $projectRoot '../PokemonAutochess')).Path
$autochessBuild = Join-Path $autochessRoot 'build'
$project = Join-Path $projectRoot 'phlosion.project.json'
$editor = Join-Path $engineBin 'PhlosionEditor.exe'
$editorPlugin = Join-Path $engineBin 'ExplorationFixtureEditorPlugin.dll'
$modelPreviewPlugin = Join-Path $autochessRoot '.phlosion/editor/Debug/PokemonModelPreviewPlugin.dll'
$gamePlugin = Join-Path $gameBuild 'Debug/CyberpunkBattleVfx.dll'
$field = Join-Path $depotRoot 'OutskirtStand/output/outskirt_battle_engine.glb'
$wes = Join-Path $depotRoot 'Wes/jacket/output/wes_field_controller_loops.glb'
$hud = Join-Path $depotRoot 'BattleHud/previews/fight_common-menu_048.png'

foreach ($path in @($project, $field, $wes, $hud)) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing project input: $path" }
}
if (-not $SkipBuild) {
    if (-not (Test-Path -LiteralPath (Join-Path $engineBuild 'CMakeCache.txt') -PathType Leaf)) {
        throw "Configure the engine's build-presentation directory first: $engineBuild"
    }
    & cmake --build $engineBuild --config Debug --target PhlosionEditor ExplorationFixtureEditorPlugin
    if ($LASTEXITCODE -ne 0) { throw 'Engine editor build failed' }
    if (-not (Test-Path -LiteralPath (Join-Path $gameBuild 'CMakeCache.txt') -PathType Leaf)) {
        if (-not $env:VCPKG_ROOT) { throw 'Set VCPKG_ROOT to configure the game adapter' }
        & cmake -S $projectRoot -B $gameBuild -G 'Visual Studio 18 2026' -A x64 `
            "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" `
            "-DVCPKG_MANIFEST_DIR=$engineRoot" `
            "-DVCPKG_INSTALLED_DIR=$(Join-Path $engineRoot 'build/vcpkg_installed')"
        if ($LASTEXITCODE -ne 0) { throw 'Game adapter configure failed' }
    }
    & cmake --build $gameBuild --config Debug --target CyberpunkBattleVfx
    if ($LASTEXITCODE -ne 0) { throw 'Game adapter build failed' }
    & cmake --build $autochessBuild --config Debug --target PokemonModelPreviewPlugin
    if ($LASTEXITCODE -ne 0) { throw 'Autochess model preview adapter build failed' }
}
foreach ($path in @($editor, $editorPlugin, $gamePlugin, $modelPreviewPlugin)) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing executable: $path" }
}
$pluginDirectory = Join-Path $projectRoot '.phlosion/editor/Debug'
New-Item -ItemType Directory -Path $pluginDirectory -Force | Out-Null
Copy-Item -LiteralPath $editorPlugin -Destination (Join-Path $pluginDirectory 'ExplorationFixtureEditorPlugin.dll') -Force
Copy-Item -LiteralPath $modelPreviewPlugin -Destination (Join-Path $pluginDirectory 'PokemonModelPreviewPlugin.dll') -Force
$previewRuntimeLibraries = @(
    'SDL2d.dll', 'SDL2_ttfd.dll', 'fastgltf.dll', 'ktx.dll',
    'freetyped.dll', 'libpng16d.dll', 'zlibd1.dll',
    'brotlicommon.dll', 'brotlidec.dll', 'bz2d.dll',
    'simdjson.dll', 'zstd.dll'
)
foreach ($name in $previewRuntimeLibraries) {
    $source = Join-Path $autochessRoot ".phlosion/editor/Debug/$name"
    if (-not (Test-Path -LiteralPath $source -PathType Leaf)) {
        throw "Missing Autochess preview runtime library: $source"
    }
    Copy-Item -LiteralPath $source -Destination (Join-Path $pluginDirectory $name) -Force
}

$names = @('PHLOSION_OUTSKIRT_BATTLE_GLB', 'PHLOSION_OUTSKIRT_WES_GLB',
    'PHLOSION_BATTLE_HUD_PNG', 'PHLOSION_BATTLE_VFX_PLUGIN',
    'PHLOSION_EXPLORATION_CASE', 'PHLOSION_EXPLORATION_API',
    'PHLOSION_EXPLORATION_AUTOMATION', 'PHLOSION_EXPLORATION_HANDSHAKE',
    'PHLOSION_BACKEND_SCREENSHOT_PATH', 'PHLOSION_BACKEND_SCREENSHOT_FRAME',
    'PHLOSION_BATTLE_AUDIO_OUTPUT')
$previous = @{}
foreach ($name in $names) { $previous[$name] = [Environment]::GetEnvironmentVariable($name, 'Process') }
Push-Location $engineRoot
try {
    [Environment]::SetEnvironmentVariable('PHLOSION_OUTSKIRT_BATTLE_GLB', $field.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_OUTSKIRT_WES_GLB', $wes.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_HUD_PNG', $hud.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_VFX_PLUGIN', $gamePlugin.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_EXPLORATION_CASE', 'outskirt-battle', 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_EXPLORATION_API', $Renderer, 'Process')
    $arguments = @("--project=$project", "--renderer=$Renderer", '--game-preview=battle',
        '--play-game-preview', "--game-aspect=$GameAspect")
    if ($Probe) {
        $aspectName = $GameAspect.Replace(':', 'x')
        $output = Join-Path $projectRoot "artifacts/editor-setup/$Renderer-$aspectName"
        New-Item -ItemType Directory -Path $output -Force | Out-Null
        $handshake = Join-Path $output 'handshake.json'
        $screenshot = Join-Path $output 'game.png'
        $log = Join-Path $output 'editor.log'
        [Environment]::SetEnvironmentVariable('PHLOSION_EXPLORATION_AUTOMATION', '1', 'Process')
        [Environment]::SetEnvironmentVariable('PHLOSION_EXPLORATION_HANDSHAKE', $handshake.Replace('\', '/'), 'Process')
        [Environment]::SetEnvironmentVariable('PHLOSION_BACKEND_SCREENSHOT_PATH', $screenshot.Replace('\', '/'), 'Process')
        [Environment]::SetEnvironmentVariable('PHLOSION_BACKEND_SCREENSHOT_FRAME', '5', 'Process')
        [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_AUDIO_OUTPUT', '0', 'Process')
        $arguments += @('--hidden', '--fixed-delta=0.016666667', '--frames=6',
            "--state-directory=$(Join-Path $output 'state')")
        $started = [DateTime]::UtcNow
        $ErrorActionPreference = 'Continue'
        try {
            & $editor @arguments *> $log
            $nativeExitCode = $LASTEXITCODE
        } finally { $ErrorActionPreference = 'Stop' }
        if ($nativeExitCode -ne 0) { throw "Editor probe exited $nativeExitCode; see $log" }
        foreach ($path in @($handshake, $screenshot)) {
            if (-not (Test-Path -LiteralPath $path -PathType Leaf) -or
                (Get-Item -LiteralPath $path).LastWriteTimeUtc -lt $started) {
                throw "Missing or stale editor probe output: $path"
            }
        }
        $state = (Get-Content -LiteralPath $handshake -Raw | ConvertFrom-Json).state
        if (-not $state.encounter.vfx_adapter -or -not $state.encounter.hud_visible) {
            throw "Battle preview did not load its game VFX adapter and HUD: $handshake"
        }
        Write-Host "PASS $Renderer editor probe: $screenshot"
    } else {
        foreach ($name in @('PHLOSION_EXPLORATION_AUTOMATION', 'PHLOSION_EXPLORATION_HANDSHAKE',
                'PHLOSION_BACKEND_SCREENSHOT_PATH', 'PHLOSION_BACKEND_SCREENSHOT_FRAME')) {
            [Environment]::SetEnvironmentVariable($name, $null, 'Process')
        }
        [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_AUDIO_OUTPUT', '1', 'Process')
        if ($Detached) {
            Start-Process -FilePath $editor -WorkingDirectory $engineRoot `
                -ArgumentList ($arguments | ForEach-Object { '"' + $_ + '"' })
            return
        }
        $ErrorActionPreference = 'Continue'
        try {
            & $editor @arguments
            $nativeExitCode = $LASTEXITCODE
        } finally { $ErrorActionPreference = 'Stop' }
        if ($nativeExitCode -ne 0) { throw "Editor exited $nativeExitCode" }
    }
} finally {
    Pop-Location
    foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name, $previous[$name], 'Process') }
}
