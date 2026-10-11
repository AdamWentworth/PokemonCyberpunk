[CmdletBinding()]
param([string]$OutputRoot='artifacts/sky-weather/rain',
    [ValidateSet('opengl','vulkan','d3d12')][string]$OnlyRenderer='', [switch]$Performance)
$ErrorActionPreference='Stop'
$output=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
$options=@{}
if ($OnlyRenderer) { $options.OnlyRenderer=$OnlyRenderer }
if ($Performance) {
    foreach ($variant in @('off','on')) { foreach ($preset in @('noon','night')) {
        & "$PSScriptRoot/Verify-SkyWeather.ps1" -WeatherPreset overcast -OnlyPreset $preset `
            -OnlyHost runtime -OnlyAspect 16x9 -Performance -DisableRain:($variant -eq 'off') `
            -OutputRoot "$output/perf-$variant" @options
    } }
} else {
    & "$PSScriptRoot/Verify-CloudWeather.ps1" -OutputRoot "$output/native" @options
    foreach ($view in @('field','battle')) {
        & "$PSScriptRoot/Verify-SkyWeather.ps1" -WeatherPreset overcast -CaptureFrame 120 `
            -Battle:($view -eq 'battle') -DisableRain -OutputRoot "$output/controls/$view" @options
    }
}
if ($OnlyRenderer) { return }
$ErrorActionPreference='Continue'
try {
    & py -3.13 "$PSScriptRoot/verify_rain_weather.py" $output $(if ($Performance) { '--performance' } else { '--matrix' })
    $verifyExit=$LASTEXITCODE
} finally { $ErrorActionPreference='Stop' }
if ($verifyExit -ne 0) { throw 'Rain qualification failed; see captured evidence.' }
