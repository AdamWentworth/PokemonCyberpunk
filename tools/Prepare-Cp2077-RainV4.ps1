[CmdletBinding()]
param([string]$ResearchRoot='D:/Projects/Research/CyberpunkRainResearch',[string]$OutputRoot,[switch]$VerifyOnly)
$ErrorActionPreference='Stop'
if (!$OutputRoot) { $OutputRoot=if ($env:PHLOSION_CP2077_RAIN_ROOT) {$env:PHLOSION_CP2077_RAIN_ROOT} else {Join-Path $PSScriptRoot '../.phlosion/cp2077-rain/v4'} }
if (!$VerifyOnly) {
    & py -3.13 "$PSScriptRoot/prepare_cp2077_rain_v4.py" --base "$PSScriptRoot/../.phlosion/cp2077-rain/v3" --research $ResearchRoot --output $OutputRoot
    if ($LASTEXITCODE -ne 0) {throw 'V4 preparation failed'}
}
& "$PSScriptRoot/Prepare-Cp2077-RainV3.ps1" -OutputRoot $OutputRoot -VerifyOnly
$manifest=Get-Content (Join-Path $OutputRoot 'v4.json') -Raw | ConvertFrom-Json
if ($manifest.schema -ne 'cyberpunk.cp2077-rain/v4') {throw 'Invalid v4 manifest'}
foreach ($layer in $manifest.layers) { foreach ($kind in @('mesh','anchors','reference')) {
    $name=$layer.layer+'_'+$kind+'.bin'
    if ((Get-FileHash (Join-Path $OutputRoot $name) -Algorithm SHA256).Hash.ToLowerInvariant() -ne $layer.($kind+'_sha256')) {throw "Invalid v4 input: $name"}
} }
Write-Host 'Verified private CP2077 v4 retail bindings; visual parity remains unmeasured.'
