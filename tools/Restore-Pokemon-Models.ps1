[CmdletBinding()]
param(
    [string]$DepotRoot = 'D:/ProjectData/Games/PokemonCyberpunk/Assets',
    [string]$GameRoot = '',
    [switch]$Apply
)

$ErrorActionPreference = 'Stop'
if (-not $GameRoot) { $GameRoot = Join-Path $PSScriptRoot '..' }
$root = (Resolve-Path -LiteralPath $GameRoot).Path
$depot = (Resolve-Path -LiteralPath $DepotRoot).Path
$publication = Join-Path $depot 'pokemon-cyberpunk/runtime'
$mappings = @(
    @{ Source = (Join-Path $publication 'assets'); Destination = (Join-Path $root 'assets') },
    @{ Source = (Join-Path $publication 'content/phlosion'); Destination = (Join-Path $root 'content/phlosion') }
)

$pending = [System.Collections.Generic.List[object]]::new()
foreach ($mapping in $mappings) {
    $source = [IO.Path]::GetFullPath($mapping.Source)
    $destination = [IO.Path]::GetFullPath($mapping.Destination)
    if (-not (Test-Path -LiteralPath $source -PathType Container)) {
        throw "Missing private model publication: $source"
    }
    $prefix = $source.TrimEnd('\', '/') + [IO.Path]::DirectorySeparatorChar
    foreach ($file in Get-ChildItem -LiteralPath $source -Recurse -File) {
        $relative = $file.FullName.Substring($prefix.Length)
        $target = Join-Path $destination $relative
        if (Test-Path -LiteralPath $target -PathType Leaf) {
            if ((Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash -ne
                (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash) {
                throw "Local model asset differs from the private depot: $target"
            }
        } else {
            $pending.Add([pscustomobject]@{ Source = $file.FullName; Destination = $target })
        }
    }
}
Write-Host "$($pending.Count) model package files need restoring."
if (-not $Apply) { return }
foreach ($item in $pending) {
    New-Item -ItemType Directory -Path (Split-Path -Parent $item.Destination) -Force | Out-Null
    Copy-Item -LiteralPath $item.Source -Destination $item.Destination
    if ((Get-FileHash -LiteralPath $item.Source -Algorithm SHA256).Hash -ne
        (Get-FileHash -LiteralPath $item.Destination -Algorithm SHA256).Hash) {
        throw "Restored model asset failed hash verification: $($item.Destination)"
    }
}
& (Join-Path $PSScriptRoot 'Verify-Pokemon-Models.ps1') -GameRoot $root
& py -3.13 (Join-Path $PSScriptRoot 'verify_umbreon_retarget.py') --game-root $root
if ($LASTEXITCODE -ne 0) { throw 'Retarget package verification failed' }
& py -3.13 (Join-Path $PSScriptRoot 'verify_umbreon_retarget.py') --game-root $root --species espeon
if ($LASTEXITCODE -ne 0) { throw 'Espeon retarget package verification failed' }
