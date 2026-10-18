[CmdletBinding()]
param(
    [ValidateSet('performance','views')][string]$Stage='performance',
    [string]$OutputRoot='artifacts/lighting-foundation/shadow-culling'
)
$ErrorActionPreference='Stop'
$root=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
New-Item -ItemType Directory -Force -Path $root | Out-Null
if($Stage -eq 'views') {
    & "$PSScriptRoot/Verify-Canopy-Neon.ps1" -Stage matrix -OutputRoot "$root/native"
    & "$PSScriptRoot/Verify-Canopy-Neon.ps1" -Stage battle -OutputRoot "$root/native"
    & "$PSScriptRoot/Verify-Canopy-Neon.ps1" -Stage controls -OutputRoot "$root/native"
    $base=@{OutskirtStation=$true;OnlyAspect='16x9';OnlyPreset='sunset';WorldHour=16.5;
        CameraYaw=3.14159265;CameraPitch=.6;RainStyle='hybrid-experiment'}
    & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -OutputRoot "$root/low-sun"
    & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -OnlyRenderer d3d12 -OnlyHost runtime -DisableShadowCulling -OutputRoot "$root/low-sun-control"
} else {
    $project=Split-Path $PSScriptRoot
    $scene=Get-Content "$project/.phlosion/outskirt-station/v1/encounter.json" -Raw | ConvertFrom-Json
    $scene.PSObject.Properties.Remove('layout');$scene.wes_spawn=@(-16,.9,-8)
    $scene | ConvertTo-Json -Depth 25 | Set-Content "$root/station-view.json"
    $base=@{OutskirtStation=$true;StationEncounter="$root/station-view.json";OnlyAspect='16x9';
        OnlyPreset='night';CameraPitch=.10;RainStyle='hybrid-experiment';WeatherPreset='clear';
        Performance=$true;OnlyHost='runtime'}
    # Both sides retain local shadows, HDR and normal bloom. Only culling changes.
    foreach($api in @(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1"))) {
        & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -OnlyRenderer $api -DisableShadowCulling -OutputRoot "$root/performance-off"
        & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -OnlyRenderer $api -OutputRoot "$root/performance-on"
    }
}
