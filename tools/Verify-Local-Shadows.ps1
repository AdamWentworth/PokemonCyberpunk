[CmdletBinding()]
param(
    [ValidateSet('probes','policies','station','performance')][string]$Stage='probes',
    [string]$OutputRoot='artifacts/lighting-foundation/local-shadows'
)
$ErrorActionPreference='Stop'
$root=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
New-Item -ItemType Directory -Force -Path $root | Out-Null
if($Stage -in @('probes','policies')) {
    $base=@{Calibration=$true;RectLightCalibration='shadow';DisableDirectionalShadows=$true;
        DisableBloom=$true;OnlyAspect='16x9';OnlyPreset='noon';CameraPitch=.6}
    if($Stage -eq 'probes') {
        & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -ShadowCalibration opaque -OutputRoot "$root/probe-on"
        & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -ShadowCalibration opaque -DisableLocalShadows -OutputRoot "$root/probe-off"
    } else {
        $base.OnlyHost='runtime'
        & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -ShadowCalibration skinned -DisableLocalShadows -OutputRoot "$root/policy-skinned-off"
        foreach($mode in @('caster-off','receiver-off','blend','unlit','skinned','masked')) {
            & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -ShadowCalibration $mode -OutputRoot "$root/policy-$mode"
        }
    }
} else {
    $project=Split-Path $PSScriptRoot
    $scene=Get-Content "$project/.phlosion/outskirt-station/v1/encounter.json" -Raw | ConvertFrom-Json
    $scene.PSObject.Properties.Remove('layout');$scene.wes_spawn=@(-16,.9,-8)
    $scene | ConvertTo-Json -Depth 25 | Set-Content "$root/station-view.json"
    $base=@{OutskirtStation=$true;StationEncounter="$root/station-view.json";OnlyAspect='16x9';
        OnlyPreset='night';CameraPitch=.10;RainStyle='hybrid-experiment';WeatherPreset='clear';DisableBloom=$true}
    if($Stage -eq 'performance') {
        $base.Performance=$true;$base.OnlyHost='runtime'
    }
    & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -DisableLocalShadows -OutputRoot "$root/$Stage-off"
    & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -OutputRoot "$root/$Stage-on"
}
