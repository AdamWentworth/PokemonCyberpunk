[CmdletBinding()]
param([string]$CatalogRoot = $(if ($env:PHLOSION_POKEMON_CATALOG_ROOT) {
    $env:PHLOSION_POKEMON_CATALOG_ROOT
} else { 'D:/ProjectData/Phlosion/PokemonModels/cooked' }), [switch]$KeepExisting)
$ErrorActionPreference = 'Stop'
$projectRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$source = (Resolve-Path -LiteralPath $CatalogRoot).Path
$manifest = Get-Content -LiteralPath (Join-Path $source 'model_catalog.json') -Raw | ConvertFrom-Json
if ($manifest.schema -ne 'phlosion-pokemon-cooked-catalog-v1' -or $manifest.model_count -lt 1) {
    throw "Invalid shared model publication: $source"
}
foreach ($relative in $manifest.objects) {
    if (-not (Test-Path -LiteralPath (Join-Path $source $relative) -PathType Leaf)) {
        throw "Incomplete shared model publication: $relative"
    }
}
# Preserve the serialized mount path and asset IDs. Only its physical provider changes.
$contentRoot = [IO.Path]::GetFullPath((Join-Path $projectRoot 'content'))
$link = [IO.Path]::GetFullPath((Join-Path $contentRoot 'autochess'))
if (-not $link.StartsWith($contentRoot + '\', [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Catalog mount escaped the project content directory.'
}
if (Test-Path -LiteralPath $link) {
    $item = Get-Item -LiteralPath $link -Force
    if (-not ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
        throw "Expected a catalog junction, found a real directory: $link"
    }
    $existing = @($item.Target) | Select-Object -First 1
    if (-not [string]::Equals($existing, $source, [StringComparison]::OrdinalIgnoreCase)) {
        if ($KeepExisting) { throw "Refusing to change existing catalog mount: $link" }
        # Nonrecursive removal deletes the junction itself; its target is untouched.
        [IO.Directory]::Delete($link)
    }
}
if (-not (Test-Path -LiteralPath $link)) { New-Item -ItemType Junction -Path $link -Target $source | Out-Null }
Write-Host "Attached $($manifest.model_count) shared Pokemon prefabs at $link"
