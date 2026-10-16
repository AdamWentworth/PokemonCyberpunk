[CmdletBinding()]
param(
    [ValidateSet('matrix','controls','showcase','battle')][string]$Stage='matrix',
    [string]$OutputRoot='artifacts/continuous-canopy'
)
$ErrorActionPreference='Stop'
$project=Split-Path $PSScriptRoot
$root=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
New-Item -ItemType Directory -Force -Path $root | Out-Null
$scene=Get-Content "$project/.phlosion/outskirt-station/v1/encounter.json" -Raw | ConvertFrom-Json
$scene.PSObject.Properties.Remove('layout');$scene.wes_spawn=@(-16,.9,-8)
$scene | ConvertTo-Json -Depth 25 | Set-Content "$root/view-front.json"
$base=@{OutskirtStation=$true;StationEncounter="$root/view-front.json";OnlyAspect='16x9';
    OnlyPreset='night';CameraPitch=.10;RainStyle='hybrid-experiment';WeatherPreset='overcast';
    RainPreset='heavy';WetnessReviewSeconds=45}
if($Stage -eq 'matrix') {
    & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -OutputRoot "$root/station-area"
} elseif($Stage -eq 'showcase') {
    & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -OnlyRenderer d3d12 -OnlyHost runtime -Performance -OutputRoot "$root/showcase"
} elseif($Stage -eq 'battle') {
    $base.Remove('StationEncounter');$base.CameraPitch=.18
    & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -Battle -OutputRoot "$root/rain-battle"
} else {
    $base.OnlyRenderer='d3d12';$base.OnlyHost='runtime'
    foreach($mode in @('lights-off','puddles-off','bloom-off','dry','noon','oblique','oblique-off')) {
        $options=$base.Clone()
        switch($mode) {
            'lights-off' {$options.DisableNightLights=$true}
            'puddles-off' {$options.DisablePuddles=$true}
            'bloom-off' {$options.DisableBloom=$true}
            'dry' {$options.WeatherPreset='clear';$options.WetnessReviewSeconds=0}
            'noon' {$options.OnlyPreset='noon';$options.WeatherPreset='clear';$options.WetnessReviewSeconds=0}
            'oblique' {$options.CameraYaw=-.42}
            'oblique-off' {$options.CameraYaw=-.42;$options.DisableNightLights=$true}
        }
        & "$PSScriptRoot/Verify-SkyWeather.ps1" @options -OutputRoot "$root/$mode"
    }
}
