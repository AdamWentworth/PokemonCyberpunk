[CmdletBinding()]
param(
    [string]$OutputRoot = 'artifacts/sky-weather/cloud-weather',
    [ValidateSet('opengl','vulkan','d3d12')][string]$OnlyRenderer = '',
    [ValidateSet('runtime','editor')][string]$OnlyHost = '',
    [ValidateSet('16x9','21x9')][string]$OnlyAspect = '',
    [ValidateSet('noon','sunset','night')][string]$OnlyPreset = '',
    [ValidateSet('field','battle')][string]$OnlyView = '',
    [ValidateSet('clear','cloudy','overcast')][string]$OnlyWeather = '',
    [switch]$LayerControls
)
$ErrorActionPreference = 'Stop'
$output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
$views = if ($OnlyView) { @($OnlyView) } else { @('field','battle') }
$weather = if ($OnlyWeather) { @($OnlyWeather) } else { @('clear','cloudy','overcast') }
$options = @{}
foreach ($key in @('OnlyRenderer','OnlyHost','OnlyAspect','OnlyPreset')) {
    if ($PSBoundParameters[$key]) { $options[$key] = $PSBoundParameters[$key] }
}
if ($LayerControls) {
    if ($OnlyView -or ($OnlyHost -and $OnlyHost -ne 'editor') -or $OnlyWeather -eq 'clear') {
        throw 'Cloud-layer controls use an editor sky view and cloudy/overcast weather.'
    }
    $options.OnlyHost = 'editor'
    $weather = if ($OnlyWeather) { @($OnlyWeather) } else { @('cloudy','overcast') }
    foreach ($preset in $weather) { foreach ($variant in @('on','off')) {
        & "$PSScriptRoot/Verify-SkyWeather.ps1" -WeatherPreset $preset -SkyOnly -CameraPitch -0.3 `
            -DisableCloudLayers:($variant -eq 'off') -OutputRoot "$output/sky-$variant/$preset" @options
    } }
    if (-not ($OnlyRenderer -or $OnlyAspect -or $OnlyPreset -or $OnlyWeather)) {
        $ErrorActionPreference = 'Continue'
        & py -3.13 "$PSScriptRoot/verify_cloud_weather.py" $output --layers
        $verifyExit = $LASTEXITCODE
        $ErrorActionPreference = 'Stop'
        if ($verifyExit -ne 0) { throw 'Cloud-layer controls failed; see the captured evidence.' }
    }
    return
}
foreach ($view in $views) { foreach ($preset in $weather) {
    & "$PSScriptRoot/Verify-SkyWeather.ps1" -WeatherPreset $preset -CaptureFrame 120 `
        -Battle:($view -eq 'battle') -OutputRoot "$output/$view/$preset" @options
} }
if (-not ($OnlyRenderer -or $OnlyHost -or $OnlyAspect -or $OnlyPreset -or $OnlyView -or $OnlyWeather)) {
    $ErrorActionPreference = 'Continue'
    & py -3.13 "$PSScriptRoot/verify_cloud_weather.py" $output
    $verifyExit = $LASTEXITCODE
    $ErrorActionPreference = 'Stop'
    if ($verifyExit -ne 0) { throw 'Cloud/weather qualification failed; see the captured evidence.' }
}
