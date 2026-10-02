# Compatibility entry point; the catalog is now a standalone private publication.
[CmdletBinding()]
param([string]$CatalogRoot = $(if ($env:PHLOSION_POKEMON_CATALOG_ROOT) {
    $env:PHLOSION_POKEMON_CATALOG_ROOT
} else { 'D:/ProjectData/Phlosion/PokemonModels/cooked' }))
& (Join-Path $PSScriptRoot 'Attach-Pokemon-Catalog.ps1') -CatalogRoot $CatalogRoot
