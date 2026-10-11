[CmdletBinding()]
param([string]$OutputRoot='artifacts/sky-weather/wet-surfaces',
    [ValidateSet('opengl','vulkan','d3d12')][string]$OnlyRenderer='',
    [switch]$Performance,
    [string]$DryBaseline='')
$ErrorActionPreference='Stop'
$output=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
$options=@{}
if ($OnlyRenderer) { $options.OnlyRenderer=$OnlyRenderer }
if ($Performance) {
    foreach ($variant in @('off','on')) { foreach ($preset in @('noon','night')) {
        & "$PSScriptRoot/Verify-SkyWeather.ps1" -WeatherPreset overcast -OnlyPreset $preset `
            -OnlyHost runtime -OnlyAspect 16x9 -Performance -WetnessReviewSeconds 45 `
            -DisableSurfaceWeather:($variant -eq 'off') -OutputRoot "$output/perf-$variant" @options
    } }
} else {
    foreach ($view in @('field','battle')) {
        foreach ($variant in @('on','off','no-puddles')) {
            & "$PSScriptRoot/Verify-SkyWeather.ps1" -WeatherPreset overcast -CaptureFrame 120 `
                -WetnessReviewSeconds 45 -Battle:($view -eq 'battle') `
                -DisableSurfaceWeather:($variant -eq 'off') -DisablePuddles:($variant -eq 'no-puddles') `
                -OutputRoot "$output/$view/$variant" @options
        }
        & "$PSScriptRoot/Verify-SkyWeather.ps1" -WeatherPreset clear -CaptureFrame 120 `
            -Battle:($view -eq 'battle') -OutputRoot "$output/$view/dry" @options
    }
}
if ($OnlyRenderer) { return }
$arguments=@($output,$(if ($Performance) {'--performance'} else {'--matrix'}))
if ($DryBaseline) { $arguments+=@('--dry-baseline',$DryBaseline) }
$ErrorActionPreference='Continue'
try { & py -3.13 "$PSScriptRoot/verify_wet_weather.py" @arguments; $verifyExit=$LASTEXITCODE }
finally { $ErrorActionPreference='Stop' }
if ($verifyExit -ne 0) { throw 'Wet surface qualification failed; see captured evidence.' }
