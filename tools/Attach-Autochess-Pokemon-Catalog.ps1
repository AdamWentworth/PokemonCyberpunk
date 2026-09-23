[CmdletBinding()]
param(
    [string]$AutochessRoot = (Join-Path $PSScriptRoot '../../PokemonAutochess')
)

$ErrorActionPreference = 'Stop'
$projectRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$source = (Resolve-Path -LiteralPath (Join-Path $AutochessRoot 'content/phlosion')).Path
$link = Join-Path $projectRoot 'content/autochess'

if (-not (Test-Path -LiteralPath (Join-Path $source 'objects') -PathType Container) -or
    -not (Test-Path -LiteralPath (Join-Path $source 'dependencies') -PathType Container)) {
    throw "The Autochess cooked Pokemon package is incomplete: $source"
}

if (Test-Path -LiteralPath $link) {
    $item = Get-Item -LiteralPath $link -Force
    $existing = @($item.Target) | Select-Object -First 1
    if (-not ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
        -not [string]::Equals($existing, $source, [StringComparison]::OrdinalIgnoreCase)) {
        throw "Cyberpunk catalog mount exists but does not point to Autochess: $link"
    }
} else {
    New-Item -ItemType Junction -Path $link -Target $source | Out-Null
}

$pokemon = @(Get-ChildItem -LiteralPath (Join-Path $link 'objects') -Recurse -Filter '*.phlo' -File |
    Where-Object { $_.FullName -notmatch '[\\/]objects[\\/]environment[\\/]' -and
        $_.Name -notmatch '^growl_.*_mesh\.phlo$' -and
        $_.Name -ne 'pokeball.phlo' })
if ($pokemon.Count -lt 500) {
    throw "Autochess catalog mount contains only $($pokemon.Count) Pokemon prefabs: $link"
}
Write-Host "Attached $($pokemon.Count) Autochess Pokemon prefabs at $link"
