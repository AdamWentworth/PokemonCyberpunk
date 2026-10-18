[CmdletBinding()]
param(
    [ValidateSet('public','station','controls','battle','performance')][string]$Stage='public',
    [string]$OutputRoot='artifacts/lighting-foundation/bounce',
    [string[]]$Apis=@(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1"))
)
$ErrorActionPreference='Stop'
$project=Split-Path $PSScriptRoot
$root=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
New-Item -ItemType Directory -Force -Path $root|Out-Null
foreach($api in $Apis){if($api -notin @(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1"))){throw "Unsupported API: $api"}}
$base=@{OnlyAspect='16x9';OnlyPreset='night';WeatherPreset='clear';RainStyle='hybrid-experiment';DisableRain=$true;DisableBloom=$true}
if($Stage -eq 'public'){
    foreach($mode in @('both','off','metal','metal-off')){
        foreach($api in $Apis){
            & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -Calibration -DiffuseCalibration $mode -OnlyRenderer $api -OutputRoot "$root/public/$mode"
        }
    }
    if($Apis -contains 'd3d12'){
        foreach($mode in @('pink','blue','blocked','outside')){
            & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -Calibration -DiffuseCalibration $mode -OnlyRenderer d3d12 -OnlyHost runtime -OutputRoot "$root/public/$mode"
        }
    }
    return
}
$scene=Get-Content "$project/.phlosion/outskirt-station/v1/encounter.json" -Raw|ConvertFrom-Json
$scene.PSObject.Properties.Remove('layout');$scene.wes_spawn=@(-18,.9,-22)
$scene|ConvertTo-Json -Depth 30|Set-Content "$root/under-canopy.json"
$base.OutskirtStation=$true;$base.StationEncounter="$root/under-canopy.json";$base.CameraPitch=.10;$base.CameraYaw=.35
if($Stage -eq 'station'){
    foreach($api in $Apis){
        & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -OnlyRenderer $api -OutputRoot "$root/station"
        & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -OnlyRenderer $api -OnlyHost runtime -DisableDiffuseBounce -OutputRoot "$root/station-off"
    }
} elseif($Stage -eq 'controls'){
    $source=Get-Content "$project/.phlosion/outskirt-station/v1/profile.json" -Raw
    foreach($mode in @('off','pink','blue','both')){
        $profile=$source|ConvertFrom-Json
        foreach($light in $profile.lights){$light.intensity=@(0,0,0)}
        foreach($fixture in $profile.fixtures){
            if(!($fixture.id.StartsWith('canopy-') -and ($mode -eq 'both' -or $fixture.id.StartsWith("canopy-$mode-")))){$fixture.condition='dead'}
        }
        $path="$root/profile-$mode.json";$profile|ConvertTo-Json -Depth 30|Set-Content $path
        & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -OutdoorProfilePath $path -OnlyRenderer d3d12 -OnlyHost runtime -OutputRoot "$root/controls/$mode"
        & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -OutdoorProfilePath $path -OnlyRenderer d3d12 -OnlyHost runtime -DisableDiffuseBounce -OutputRoot "$root/controls/$mode-off"
    }
} elseif($Stage -eq 'battle'){
    $base.Remove('StationEncounter');$base.Remove('DisableBloom');$base.Remove('DisableRain');$base.WeatherPreset='overcast';$base.RainPreset='heavy';$base.WetnessReviewSeconds=45;$base.CameraPitch=.18
    foreach($api in $Apis){& "$PSScriptRoot/Verify-SkyWeather.ps1" @base -Battle -OnlyRenderer $api -OutputRoot "$root/battle"}
} else {
    $base.Remove('DisableBloom');$base.Remove('DisableRain');$base.Performance=$true;$base.OnlyHost='runtime'
    foreach($api in $Apis){
        & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -OnlyRenderer $api -DisableDiffuseBounce -OutputRoot "$root/performance-off"
        & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -OnlyRenderer $api -OutputRoot "$root/performance-on"
    }
}
