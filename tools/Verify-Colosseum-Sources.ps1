[CmdletBinding()]
param([Parameter(Mandatory)][string]$DepotRoot)

# Offline publication check. Normal launches verify the pinned prepared files.
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'CyberpunkContent.ps1')
$paths = Get-CyberpunkContentPaths -ProjectRoot (Join-Path $PSScriptRoot '..') -DepotRoot $DepotRoot
$command = Get-Content -LiteralPath $paths.CommandFontManifest -Raw | ConvertFrom-Json
$font = Get-Content -LiteralPath $paths.FontManifest -Raw | ConvertFrom-Json
if ($command.source_sha1 -ne '870e8b9693ca780782d80f22a6a4572d8ba9458f' -or
    $command.source_rel_sha256 -ne '0c89e679305f5e84eff3c774b542120c727ff350a0841cfc516235b3556df69e' -or
    (Get-FileHash -Algorithm SHA1 -LiteralPath (Resolve-CyberpunkProvenancePath $command.source $paths.DepotRoot)).Hash.ToLowerInvariant() -ne $command.source_sha1 -or
    (Get-FileHash -Algorithm SHA256 -LiteralPath (Resolve-CyberpunkProvenancePath $command.source_rel $paths.DepotRoot)).Hash.ToLowerInvariant() -ne $command.source_rel_sha256) {
    throw 'Colosseum font source differs from its recovered publication'
}
if ((Get-FileHash -Algorithm SHA256 -LiteralPath (Resolve-CyberpunkProvenancePath $font.source $paths.DepotRoot)).Hash.ToLowerInvariant() -ne $font.source_sha256 -or @($font.sources).Count -lt 4) {
    throw 'Battle reference font source differs from its publication'
}
foreach ($source in $font.sources) {
    $path = Resolve-CyberpunkProvenancePath $source.path $paths.DepotRoot
    if ((Get-FileHash -Algorithm SHA256 -LiteralPath $path).Hash.ToLowerInvariant() -ne $source.sha256) {
        throw "Battle font reference source differs: $($source.path)"
    }
}
Write-Host 'PASS Colosseum font source binaries and reference images'
