[CmdletBinding()]
param([string]$OutputRoot='artifacts/lighting-foundation/local-haze/accepted')
$ErrorActionPreference='Stop'
$root=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
New-Item -ItemType Directory -Force $root | Out-Null
$scene=Get-Content "$PSScriptRoot/../.phlosion/outskirt-station/v1/encounter.json" -Raw | ConvertFrom-Json
$scene.PSObject.Properties.Remove('layout');$scene.wes_spawn=@(-16,.9,-8)
$scene | ConvertTo-Json -Depth 25 | Set-Content "$root/view-front.json"
$base=@{OutskirtStation=$true;StationEncounter="$root/view-front.json";OnlyAspect='16x9';
    OnlyPreset='night';CameraPitch=.10;RainStyle='hybrid-experiment';WeatherPreset='overcast';
    RainPreset='heavy';WetnessReviewSeconds=45;DisableRain=$true;DisableBloom=$true}
foreach($api in @(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1"))) {
    & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -OnlyRenderer $api -OutputRoot "$root/air"
}
& "$PSScriptRoot/Verify-SkyWeather.ps1" @base -OnlyRenderer d3d12 -OnlyHost runtime -DisableLocalHaze -OutputRoot "$root/air-off"
& "$PSScriptRoot/Verify-SkyWeather.ps1" @base -OnlyRenderer d3d12 -OnlyHost runtime -CameraYaw -.42 -OutputRoot "$root/air-oblique"
& "$PSScriptRoot/Verify-SkyWeather.ps1" @base -OnlyRenderer d3d12 -OnlyHost runtime -CameraYaw -.42 -DisableLocalHaze -OutputRoot "$root/air-oblique-off"
foreach($stage in @('matrix','battle','controls','signage')) {
    & "$PSScriptRoot/Verify-Canopy-Neon.ps1" -Stage $stage -OutputRoot $root
}
