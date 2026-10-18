[CmdletBinding()]
param(
    [string]$OutputRoot='artifacts/agent-work/rain-quality/r4-local',
    [ValidateSet('','vulkan','d3d12')][string]$OnlyRenderer='',
    [switch]$SkipDeviceProbe,
    [switch]$Performance
)
$ErrorActionPreference='Stop'
$projectRoot=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
Set-Location $projectRoot
$root=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
$rendererOptions=@{}
if($OnlyRenderer){$rendererOptions.OnlyRenderer=$OnlyRenderer}
if($Performance) {
    $prior=[Environment]::GetEnvironmentVariable('PHLOSION_DISABLE_LOCAL_RAIN_AUDIO','Process')
    try {
        foreach($api in @(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1"))) {
            if($OnlyRenderer -and $api -ne $OnlyRenderer){continue}
            foreach($time in @('noon','night')) {
                foreach($variant in @('off','on')) {
                    $env:PHLOSION_DISABLE_LOCAL_RAIN_AUDIO=if($variant -eq 'off'){'1'}else{'0'}
                    & "$PSScriptRoot/Verify-SkyWeather.ps1" -Performance -OnlyHost runtime -OnlyRenderer $api -OnlyAspect 16x9 `
                        -OnlyPreset $time -WeatherPreset overcast -RainPreset heavy -WetnessReviewSeconds 45 -OutputRoot "$root/cost/$variant"
                }
            }
        }
    } finally { [Environment]::SetEnvironmentVariable('PHLOSION_DISABLE_LOCAL_RAIN_AUDIO',$prior,'Process') }
    if(!$OnlyRenderer) {
        & py -3.13 "$PSScriptRoot/verify_local_rain_audio.py" "$root/cost" --performance
        if($LASTEXITCODE -ne 0){throw 'Local rain cost check failed'}
    }
    return
}
& "$PSScriptRoot/Verify-SkyWeather.ps1" @rendererOptions -OnlyAspect 16x9 -OnlyPreset noon `
    -WeatherPreset overcast -RainPreset steady -CaptureFrame 420 -ReplayPath tests/rain_profile_transition_replay.json `
    -OutputRoot "$root/transitions"
& "$PSScriptRoot/Verify-SkyWeather.ps1" @rendererOptions -OnlyAspect 16x9 -OnlyPreset cycle `
    -CycleSeconds 120 -WeatherPreset cycle -WeatherCycleSeconds 4 -RainPreset heavy -WetnessReviewSeconds 45 `
    -CaptureFrame 240 -ReplayPath tests/rain_audio_clock_replay.json -OutputRoot "$root/clock"
$values=@{PHLOSION_WORLD_ENVIRONMENT='noon';PHLOSION_WORLD_WEATHER='overcast';PHLOSION_RAIN_PRESET='heavy';
    PHLOSION_WORLD_ENVIRONMENT_TRACE='1';PHLOSION_WORLD_WETNESS_REVIEW_SECONDS='45';PHLOSION_WEATHER_AUDIO_OUTPUT='0'}
$previous=@{}
foreach($name in $values.Keys){$previous[$name]=[Environment]::GetEnvironmentVariable($name,'Process')}
try {
    foreach($name in $values.Keys){[Environment]::SetEnvironmentVariable($name,$values[$name],'Process')}
    foreach($phase in @('entry','returned')) {
        & "$PSScriptRoot/Verify-Outskirt-Interior.ps1" @rendererOptions -OnlyPhase $phase -OutputRoot "$root/interior"
    }
} finally {
    foreach($name in $previous.Keys){[Environment]::SetEnvironmentVariable($name,$previous[$name],'Process')}
}
if($OnlyRenderer){return}
foreach($case in @(@('transitions','--transitions'),@('clock','--clock'),@('interior','--interior'))) {
    & py -3.13 "$PSScriptRoot/verify_rain_presets.py" "$root/$($case[0])" $case[1] --profile heavy
    if($LASTEXITCODE -ne 0){throw "Rain state check failed: $($case[0])"}
}
& py -3.13 "$PSScriptRoot/verify_local_rain_audio.py" $root
if($LASTEXITCODE -ne 0){throw 'Local rain native checks failed'}
& ./build/RelWithDebInfo/CyberpunkWeatherAcousticsTests.exe --audio-review "$root/audio"
if($LASTEXITCODE -ne 0){throw 'Local rain audio review failed'}
if(!$SkipDeviceProbe) {
    & ./build/RelWithDebInfo/CyberpunkWeatherSurfacesTests.exe --device-probe
    if($LASTEXITCODE -ne 0){throw 'Weather device probe failed'}
}
