[CmdletBinding()]
param(
    [string]$OutputRoot = 'artifacts/agent-work/cp2077-rain/comparison',
    [ValidateSet('current','cp2077')][string]$OnlyRainStyle = '',
    [ValidateSet('core','motion','performance','interior')][string]$Stage = 'core'
)
$ErrorActionPreference = 'Stop'
$projectRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if (![IO.Path]::IsPathRooted($OutputRoot)) { $OutputRoot=Join-Path $projectRoot $OutputRoot }
New-Item -ItemType Directory -Path $OutputRoot -Force | Out-Null
& "$PSScriptRoot/Prepare-Cp2077-Rain.ps1" -VerifyOnly
$common=@{OnlyPreset='noon';OnlyAspect='16x9';WeatherPreset='overcast';RainPreset='heavy';WetnessReviewSeconds=45;CaptureFrame=120}
if ($Stage -eq 'core') {
    $styles=if ($OnlyRainStyle) { @($OnlyRainStyle) } else { @('current','cp2077') }
    foreach ($style in $styles) {
        foreach ($view in @('field','battle')) {
            & "$PSScriptRoot/Verify-SkyWeather.ps1" @common -RainStyle $style -Battle:($view -eq 'battle') -OutputRoot "$OutputRoot/$style/$view"
        }
        & "$PSScriptRoot/Verify-SkyWeather.ps1" -OnlyPreset noon -OnlyAspect 16x9 -WeatherPreset clear -RainStyle $style -CaptureFrame 120 -OutputRoot "$OutputRoot/$style/dry"
        & "$PSScriptRoot/Verify-SkyWeather.ps1" -OnlyPreset night -OnlyAspect 16x9 -WeatherPreset overcast -RainPreset heavy -RainStyle $style `
            -WetnessReviewSeconds 45 -CaptureFrame 120 -OutskirtBlockout -OutputRoot "$OutputRoot/$style/blockout-night"
    }
}
if ($Stage -eq 'motion') {
    foreach ($frame in @(126,140,180)) {
        & "$PSScriptRoot/Verify-SkyWeather.ps1" -OnlyPreset noon -OnlyAspect 16x9 -WeatherPreset overcast -RainPreset heavy -RainStyle cp2077 `
            -WetnessReviewSeconds 45 -CaptureFrame $frame -ReplayPath "$PSScriptRoot/../tests/rain_contacts_replay.json" -OutputRoot "$OutputRoot/motion/frame-$frame"
    }
}
if ($Stage -eq 'performance') {
    foreach ($api in @(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1"))) {
        foreach ($style in @('current','cp2077')) {
            & "$PSScriptRoot/Verify-SkyWeather.ps1" -OnlyPreset noon -OnlyAspect 16x9 -OnlyHost runtime -OnlyRenderer $api `
                -WeatherPreset overcast -RainPreset heavy -RainStyle $style -Performance -OutputRoot "$OutputRoot/performance/$api/$style"
        }
    }
}
if ($Stage -eq 'interior') {
    $settings=@{
        PHLOSION_RAIN_STYLE='cp2077'; PHLOSION_WORLD_ENVIRONMENT='noon'
        PHLOSION_WORLD_WEATHER='overcast'; PHLOSION_RAIN_PRESET='heavy'
        PHLOSION_WORLD_ENVIRONMENT_TRACE='1'; PHLOSION_WORLD_WETNESS_REVIEW_SECONDS='45'
        PHLOSION_WEATHER_AUDIO_OUTPUT='0'
    }
    $previous=@{}
    foreach ($name in $settings.Keys) { $previous[$name]=[Environment]::GetEnvironmentVariable($name,'Process') }
    try {
        foreach ($name in $settings.Keys) { [Environment]::SetEnvironmentVariable($name,$settings[$name],'Process') }
        foreach ($phase in @('entry','returned')) {
            & "$PSScriptRoot/Verify-Outskirt-Interior.ps1" -OnlyPhase $phase -FullDraws -OutputRoot "$OutputRoot/interior"
        }
    } finally {
        foreach ($name in $previous.Keys) { [Environment]::SetEnvironmentVariable($name,$previous[$name],'Process') }
    }
}
