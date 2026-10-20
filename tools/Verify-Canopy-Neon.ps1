[CmdletBinding()]
param(
    [ValidateSet('matrix','controls','showcase','battle','reflections','actors','reflection-performance','signage')][string]$Stage='matrix',
    [string]$OutputRoot='artifacts/continuous-canopy',
    [switch]$UseLtcRectLights,
    [switch]$UsePcfLocalShadows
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
    RainPreset='heavy';WetnessReviewSeconds=45;UseLtcRectLights=$UseLtcRectLights.IsPresent;UsePcfLocalShadows=$UsePcfLocalShadows.IsPresent}
if($Stage -eq 'matrix') {
    & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -OutputRoot "$root/station-area"
} elseif($Stage -eq 'showcase') {
    & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -OnlyRenderer d3d12 -OnlyHost runtime -Performance -OutputRoot "$root/showcase"
} elseif($Stage -eq 'battle') {
    $base.Remove('StationEncounter');$base.CameraPitch=.18
    & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -Battle -OutputRoot "$root/rain-battle"
} elseif($Stage -eq 'reflection-performance') {
    $base.OnlyHost='runtime';$base.Performance=$true
    foreach($api in @(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1"))) { foreach($mode in @('off','on')) {
        $options=$base.Clone();$options.OnlyRenderer=$api
        $options.DisablePlanarReflections=($mode -eq 'off')
        & "$PSScriptRoot/Verify-SkyWeather.ps1" @options -OutputRoot "$root/performance-$mode"
    } }
} elseif($Stage -eq 'signage') {
    $scene.wes_spawn=@(-18,.9,-5)
    $scene | ConvertTo-Json -Depth 25 | Set-Content "$root/view-signage.json"
    $base.StationEncounter="$root/view-signage.json";$base.DisableRain=$true;$base.CameraYaw=-.6
    foreach($api in @(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1"))) {
        & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -OnlyRenderer $api -OutputRoot "$root/signage"
    }
    # Exclude post-process glow from the emission-only reflection oracle.
    $base.DisableBloom=$true
    & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -OnlyRenderer d3d12 -OnlyHost runtime -OutputRoot "$root/signage-isolated"
    # Disable emitted glyphs only: keep proxy lighting, fixture gain and weather
    # identical so their reflected shapes can be isolated from broad illumination.
    $signProfile=Get-Content "$project/.phlosion/outskirt-station/v1/profile.json" -Raw | ConvertFrom-Json
    foreach($fixture in $signProfile.fixtures) {
        if($fixture.id -in @('main-sign','booze-sign','open-sign')) { $fixture.emission=0 }
    }
    $signProfile | ConvertTo-Json -Depth 25 | Set-Content "$root/signage-off-profile.json"
    & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -OnlyRenderer d3d12 -OnlyHost runtime `
        -OutdoorProfilePath "$root/signage-off-profile.json" -OutputRoot "$root/signage-isolated-off"
} elseif($Stage -eq 'actors') {
    # A grazing view puts the reflected body inside the existing foreground puddle.
    $scene.wes_spawn=@(-17,.9,-12)
    $scene | ConvertTo-Json -Depth 25 | Set-Content "$root/view-actor.json"
    $base.StationEncounter="$root/view-actor.json";$base.CameraPitch=.08;$base.CameraDistance=14
    # Preserve the view-dependent reflection while resolving it at gameplay size.
    $base.FullHdCapture=$true
    $base.DisableRain=$true;$base.DisableBloom=$true;$base.OnlyHost='runtime'
    foreach($api in @(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1"))) {
        foreach($mode in @('on','off')) {
            & "$PSScriptRoot/Verify-SkyWeather.ps1" @base -OnlyRenderer $api `
                -DisableReflectedPlayer:($mode -eq 'off') -OutputRoot "$root/reflection-actor-$mode"
        }
    }
} elseif($Stage -eq 'reflections') {
    $base.OnlyRenderer='d3d12';$base.OnlyHost='runtime'
    foreach($mode in @('reflection-off','reflection-dry-off','reflection-oblique-off','reflection-visible','reflection-visible-off','reflection-legacy','reflection-legacy-off')) {
        $options=$base.Clone()
        if($mode -notin @('reflection-visible','reflection-legacy')) { $options.DisablePlanarReflections=$true }
        if($mode -eq 'reflection-dry-off') { $options.WeatherPreset='clear';$options.WetnessReviewSeconds=0 }
        if($mode -eq 'reflection-oblique-off') { $options.CameraYaw=-.42 }
        if($mode -like 'reflection-visible*') { $options.DisableRain=$true }
        if($mode -like 'reflection-legacy*') { $options.DisableSceneRadiance=$true }
        & "$PSScriptRoot/Verify-SkyWeather.ps1" @options -OutputRoot "$root/$mode"
    }
    foreach($api in @(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1"))) {
        if($api -eq 'd3d12') { continue }
        $options=$base.Clone();$options.OnlyRenderer=$api;$options.DisablePlanarReflections=$true
        & "$PSScriptRoot/Verify-SkyWeather.ps1" @options -OutputRoot "$root/reflection-off"
    }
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
