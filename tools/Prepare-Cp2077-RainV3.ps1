[CmdletBinding()]
param([string]$ResearchRoot='D:/Projects/Research/CyberpunkRainResearch',[string]$OutputRoot,[switch]$VerifyOnly)
$ErrorActionPreference='Stop'
if (!$OutputRoot) { $OutputRoot=if ($env:PHLOSION_CP2077_RAIN_ROOT) {$env:PHLOSION_CP2077_RAIN_ROOT} else {Join-Path $PSScriptRoot '../.phlosion/cp2077-rain/v3'} }
if (!$VerifyOnly) {
    & py -3.13 "$PSScriptRoot/prepare_cp2077_rain_v3.py" --base "$PSScriptRoot/../.phlosion/cp2077-rain/v2" --splash "$ResearchRoot/raw/v3/fx_water_splash_small_2x2.dds" --output $OutputRoot
    if ($LASTEXITCODE -ne 0) {throw 'V3 preparation failed'}
}
& "$PSScriptRoot/Prepare-Cp2077-RainV2.ps1" -OutputRoot $OutputRoot -VerifyOnly
$manifest=Get-Content (Join-Path $OutputRoot 'v3.json') -Raw | ConvertFrom-Json
if ($manifest.schema -ne 'cyberpunk.cp2077-rain/v3' -or
    (Get-FileHash (Join-Path $OutputRoot 'splash_mips.bin') -Algorithm SHA256).Hash.ToLowerInvariant() -ne $manifest.splash_sha256) {throw 'Invalid v3 splash package'}
Write-Host 'Verified private CP2077 v3 inputs; retail visual parity remains unmeasured.'
