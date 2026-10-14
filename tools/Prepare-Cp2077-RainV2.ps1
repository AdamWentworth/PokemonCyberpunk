[CmdletBinding()]
param(
    [string]$ResearchRoot = 'D:/Projects/Research/CyberpunkRainResearch',
    [string]$OutputRoot,
    [switch]$VerifyOnly
)
$ErrorActionPreference = 'Stop'
if (!$OutputRoot) {
    $OutputRoot = if ($env:PHLOSION_CP2077_RAIN_ROOT) { $env:PHLOSION_CP2077_RAIN_ROOT } else {
        Join-Path $PSScriptRoot '../.phlosion/cp2077-rain/v2'
    }
}
if (!$VerifyOnly) {
    & py -3.13 "$PSScriptRoot/prepare_cp2077_rain_v2.py" --base "$PSScriptRoot/../.phlosion/cp2077-rain/v1" `
        --wind "$ResearchRoot/raw/v2-wind/game_wind_noise.dds" --output $OutputRoot
    if ($LASTEXITCODE -ne 0) { throw 'V2 preparation failed; authored DDS wind export is required' }
}
& "$PSScriptRoot/Prepare-Cp2077-Rain.ps1" -OutputRoot $OutputRoot -VerifyOnly
$manifest = Get-Content -LiteralPath (Join-Path $OutputRoot 'v2.json') -Raw | ConvertFrom-Json
if ($manifest.schema -ne 'cyberpunk.cp2077-rain/v2' -or $manifest.wind_lod -ne 3 -or
    (Get-FileHash -LiteralPath (Join-Path $OutputRoot 'wind_lod3.bin') -Algorithm SHA256).Hash.ToLowerInvariant() -ne $manifest.wind_sha256) {
    throw 'Invalid v2 wind package'
}
if ($manifest.masks.Count -ne 2) { throw 'Incomplete v2 mask package' }
foreach ($mask in $manifest.masks) {
    if ($mask.file -notin @('rain_system_drop_mips.bin','rain_system_cylinder_mips.bin') -or
        (Get-FileHash -LiteralPath (Join-Path $OutputRoot $mask.file) -Algorithm SHA256).Hash.ToLowerInvariant() -ne $mask.sha256) {
        throw 'Invalid v2 authored mask mip chain'
    }
}
Write-Host 'Verified private CP2077 v2 inputs; visual parity is unmeasured.'
