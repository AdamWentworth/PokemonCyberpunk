[CmdletBinding()]
param([string]$OutputRoot, [switch]$VerifyOnly)
$ErrorActionPreference = 'Stop'
if (!$OutputRoot -and $env:PHLOSION_CP2077_RAIN_ROOT) { $OutputRoot = $env:PHLOSION_CP2077_RAIN_ROOT }
& (Join-Path $PSScriptRoot 'Prepare-EnvironmentPackage.ps1') -Id 'cp2077-rain-v1' -OutputRoot $OutputRoot -VerifyOnly:$VerifyOnly
