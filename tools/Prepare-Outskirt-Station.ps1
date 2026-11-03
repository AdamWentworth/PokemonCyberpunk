[CmdletBinding()]
param(
    [string]$SourceBlend = 'D:/Projects/Authoring/PokemonCyberpunk/OutskirtStand/04_blender/main_scene_v02/outskirt-stand-main-scene-v02.blend',
    [string]$Blender = 'C:/Program Files/Blender Foundation/Blender 4.5/blender.exe',
    [string]$GroundSource = 'D:/Projects/Authoring/PokemonCyberpunk/OutskirtStand/00_references/desert_scouting/raw',
    [string]$RockSource = 'D:/Projects/Authoring/PokemonCyberpunk/OutskirtStand/00_references/desert_detail_v01/raw',
    [string]$RoadSource = 'D:/Projects/Authoring/PokemonCyberpunk/OutskirtStand/00_references/desert_roads_v01/raw',
    [string]$OutputRoot,
    [switch]$Force
)
$ErrorActionPreference = 'Stop'
$projectRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
if (!$OutputRoot) { $OutputRoot = Join-Path $projectRoot '.phlosion/outskirt-station/v1' }
$OutputRoot = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
# Explicit source arguments or -Force select the authoring workflow.
$authoring = $Force -or @('SourceBlend','GroundSource','RockSource','RoadSource' | Where-Object { $PSBoundParameters.ContainsKey($_) }).Count -gt 0
if (!$authoring) {
    & (Join-Path $PSScriptRoot 'Prepare-EnvironmentPackage.ps1') -Id 'outskirt-station-v1' -OutputRoot $OutputRoot
    & (Join-Path $PSScriptRoot 'Prepare-EnvironmentPackage.ps1') -Id 'outskirt-indirect-v1' -OutputRoot $OutputRoot
    & (Join-Path $PSScriptRoot 'Prepare-Outskirt-Foliage.ps1') -OutputRoot (Join-Path $OutputRoot 'foliage')
    return
}
$SourceBlend = (Resolve-Path -LiteralPath $SourceBlend).Path
$GroundSource = (Resolve-Path -LiteralPath $GroundSource).Path
$RockSource = (Resolve-Path -LiteralPath $RockSource).Path
$RoadSource = (Resolve-Path -LiteralPath $RoadSource).Path
$exporter = Join-Path $PSScriptRoot 'export_outskirt_station.py'
$manifestPath = Join-Path $OutputRoot 'manifest.json'
$sourceHash = (Get-FileHash -LiteralPath $SourceBlend -Algorithm SHA256).Hash.ToLowerInvariant()
$recipeNames = @('export_outskirt_station.py','outskirt_station_bake.py','outskirt_desert_ground.py','outskirt_desert_rocks.py','outskirt_desert_road.py','outskirt_road_materials.py','outskirt_road_layout.py','outskirt_station_lighting.py')
if (!$Force -and (Test-Path -LiteralPath $manifestPath)) {
    $manifest = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
    $current = $manifest.source_sha256 -eq $sourceHash
    foreach ($name in $recipeNames) {
        $current = $current -and $manifest.recipes.$name -eq (Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant()
    }
    $current = $current -and $manifest.ground.source -eq $GroundSource
    $current = $current -and @($manifest.ground.inputs.PSObject.Properties).Count -eq 8
    foreach ($inputMap in $manifest.ground.inputs.PSObject.Properties) {
        $path = Join-Path $GroundSource $inputMap.Name
        $current = $current -and (Test-Path -LiteralPath $path)
        if ($current) { $current = $inputMap.Value -eq (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() }
    }
    foreach ($name in @('station.glb','profile.json','encounter.json','fixtures.json')) {
        $path = Join-Path $OutputRoot $name
        $current = $current -and (Test-Path -LiteralPath $path)
        if ($current) { $current = $manifest.outputs.$name -eq (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() }
    }
    $current = $current -and $manifest.rocks.source -eq $RockSource
    $current = $current -and @($manifest.rocks.inputs.PSObject.Properties).Count -eq 7
    foreach ($rockInput in $manifest.rocks.inputs.PSObject.Properties) {
        $path = Join-Path $RockSource $rockInput.Name
        $current = $current -and (Test-Path -LiteralPath $path)
        if ($current) { $current = $rockInput.Value -eq (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() }
    }
    $current = $current -and $manifest.road.source -eq $RoadSource
    $current = $current -and @($manifest.road.inputs.PSObject.Properties).Count -eq 3
    foreach ($roadInput in $manifest.road.inputs.PSObject.Properties) {
        $path = Join-Path $RoadSource $roadInput.Name
        $current = $current -and (Test-Path -LiteralPath $path)
        if ($current) { $current = $roadInput.Value -eq (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() }
    }
    if ($current) {
        & (Join-Path $PSScriptRoot 'Prepare-Outskirt-Foliage.ps1') -OutputRoot (Join-Path $OutputRoot 'foliage') -Force
        Write-Host "Detailed station export current: $OutputRoot"; return
    }
}
New-Item -ItemType Directory -Path $OutputRoot -Force | Out-Null
$log = Join-Path $OutputRoot 'export.log'
& $Blender --background --factory-startup $SourceBlend --python-exit-code 1 --python $exporter -- --output $OutputRoot --ground-source $GroundSource --rock-source $RockSource --road-source $RoadSource *> $log
if ($LASTEXITCODE -ne 0) { Get-Content -LiteralPath $log -Tail 35; throw "Detailed station export failed. See $log" }
if ((Get-FileHash -LiteralPath $SourceBlend -Algorithm SHA256).Hash.ToLowerInvariant() -ne $sourceHash) { throw 'Source Blender file changed during export' }
Write-Host "Exported detailed Outskirt station: $OutputRoot"
& (Join-Path $PSScriptRoot 'Prepare-Outskirt-Foliage.ps1') -OutputRoot (Join-Path $OutputRoot 'foliage') -Force
