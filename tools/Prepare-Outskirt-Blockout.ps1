[CmdletBinding()]
param(
    [string]$SourceBlend = 'D:/Projects/Authoring/PokemonCyberpunk/OutskirtStand/04_blender/blockout_v01/outskirt-stand-blockout-v01.blend',
    [string]$Blender = 'C:/Program Files/Blender Foundation/Blender 4.5/blender.exe',
    [string]$OutputRoot,
    [switch]$Force
)
$ErrorActionPreference = 'Stop'
$projectRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
if (!$OutputRoot) { $OutputRoot = Join-Path $projectRoot '.phlosion/outskirt-blockout/v1' }
$OutputRoot = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
$SourceBlend = (Resolve-Path -LiteralPath $SourceBlend).Path
$exporter = Join-Path $PSScriptRoot 'export_outskirt_blockout.py'
$manifestPath = Join-Path $OutputRoot 'manifest.json'
$sourceHash = (Get-FileHash -LiteralPath $SourceBlend -Algorithm SHA256).Hash.ToLowerInvariant()
$recipeHash = (Get-FileHash -LiteralPath $exporter -Algorithm SHA256).Hash.ToLowerInvariant()
if (!$Force -and (Test-Path -LiteralPath $manifestPath)) {
    $manifest = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
    $complete = @('station.glb','profile.json','encounter.json') | Where-Object { !(Test-Path -LiteralPath (Join-Path $OutputRoot $_)) }
    if (!$complete -and $manifest.source_sha256 -eq $sourceHash -and $manifest.exporter_sha256 -eq $recipeHash -and
        (Get-FileHash -LiteralPath (Join-Path $OutputRoot 'station.glb') -Algorithm SHA256).Hash.ToLowerInvariant() -eq $manifest.geometry_sha256) {
        Write-Host "Blockout export current: $OutputRoot"
        return
    }
}
New-Item -ItemType Directory -Path $OutputRoot -Force | Out-Null
$log = Join-Path $OutputRoot 'export.log'
& $Blender --background --factory-startup $SourceBlend --python-exit-code 1 --python $exporter -- --output $OutputRoot *> $log
if ($LASTEXITCODE -ne 0) { Get-Content -LiteralPath $log -Tail 35; throw "Blender blockout export failed. See $log" }
Write-Host "Exported Outskirt blockout: $OutputRoot"
