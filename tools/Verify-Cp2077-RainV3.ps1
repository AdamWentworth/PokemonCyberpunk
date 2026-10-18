[CmdletBinding()]
param(
    [string]$OutputRoot = 'artifacts/cp2077-v3',
    [ValidateSet('core','motion','interior','performance','comparison','splash')][string]$Stage = 'core',
    [ValidateSet('vulkan','d3d12')][string]$OnlyRenderer = '',
    [ValidateSet('wet','norain','dry','battle','night','current','v1','v2')][string[]]$Views = @('wet','norain','dry','battle','night','current','v1','v2')
)
$ErrorActionPreference = 'Stop'
$project = (Resolve-Path "$PSScriptRoot/..").Path
if (![IO.Path]::IsPathRooted($OutputRoot)) { $OutputRoot=Join-Path $project $OutputRoot }
& "$PSScriptRoot/Prepare-Cp2077-RainV3.ps1" -VerifyOnly
$api = @{}
if ($OnlyRenderer) { $api.OnlyRenderer=$OnlyRenderer }
$common = @{OnlyPreset='noon';OnlyAspect='16x9';WeatherPreset='overcast';RainPreset='heavy';RainStyle='cp2077-v3';CaptureFrame=120}
if ($Stage -eq 'comparison') {
    & "$PSScriptRoot/Verify-SkyWeather.ps1" @common @api -WetnessReviewSeconds 45 -OutputRoot "$OutputRoot/comparison"
}
if ($Stage -eq 'core') {
    foreach ($view in $Views) {
        $options=$common.Clone()
        if ($view -eq 'norain') { $options.DisableRain=$true }
        if ($view -eq 'dry') { $options.WeatherPreset='clear';$options.RainPreset='steady' }
        if ($view -eq 'battle') { $options.Battle=$true }
        if ($view -eq 'night') { $options.OnlyPreset='night';$options.OutskirtBlockout=$true;$options.WetnessReviewSeconds=45 }
        if ($view -in @('current','v1','v2')) { $options.RainStyle=if ($view -eq 'current') {'current'} elseif ($view -eq 'v2') {'cp2077-v2'} else {'cp2077'};$options.WetnessReviewSeconds=45 }
        & "$PSScriptRoot/Verify-SkyWeather.ps1" @options @api -OutputRoot "$OutputRoot/core/$view"
    }
}
if ($Stage -eq 'motion') {
    foreach ($frame in @(126,140,180)) {
        $options=$common.Clone();$options.CaptureFrame=$frame
        & "$PSScriptRoot/Verify-SkyWeather.ps1" @options @api -WetnessReviewSeconds 45 `
            -ReplayPath "$project/tests/rain_contacts_replay.json" -OutputRoot "$OutputRoot/motion/frame-$frame"
    }
}
if ($Stage -eq 'splash') {
    $previous=[Environment]::GetEnvironmentVariable('PHLOSION_CP2077_DISABLE_SPLASHES','Process')
    try {
        foreach ($condition in @('enabled','disabled')) {
            $env:PHLOSION_CP2077_DISABLE_SPLASHES=if ($condition -eq 'disabled') {'1'} else {'0'}
            & "$PSScriptRoot/Verify-SkyWeather.ps1" @common @api -OnlyHost runtime -CameraPitch 0.5 `
                -WetnessReviewSeconds 45 -OutputRoot "$OutputRoot/splash/$condition"
        }
    } finally { [Environment]::SetEnvironmentVariable('PHLOSION_CP2077_DISABLE_SPLASHES',$previous,'Process') }
}
if ($Stage -eq 'performance') {
    $apis=if ($OnlyRenderer) { @($OnlyRenderer) } else { @(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1")) }
    foreach ($renderer in $apis) { foreach ($style in @('current','cp2077-v3')) {
        & "$PSScriptRoot/Verify-SkyWeather.ps1" -OnlyPreset noon -OnlyAspect 16x9 -OnlyHost runtime -OnlyRenderer $renderer `
            -WeatherPreset overcast -RainPreset heavy -RainStyle $style -Performance -OutputRoot "$OutputRoot/performance/$renderer/$style"
    } }
}
if ($Stage -eq 'interior') {
    $settings=@{PHLOSION_RAIN_STYLE='cp2077-v3';PHLOSION_WORLD_ENVIRONMENT='noon';PHLOSION_WORLD_WEATHER='overcast';
        PHLOSION_RAIN_PRESET='heavy';PHLOSION_WORLD_ENVIRONMENT_TRACE='1';PHLOSION_WORLD_WETNESS_REVIEW_SECONDS='45';PHLOSION_WEATHER_AUDIO_OUTPUT='0'}
    $previous=@{}
    foreach ($name in $settings.Keys) { $previous[$name]=[Environment]::GetEnvironmentVariable($name,'Process') }
    try {
        foreach ($name in $settings.Keys) { [Environment]::SetEnvironmentVariable($name,$settings[$name],'Process') }
        foreach ($phase in @('entry','returned')) {
            & "$PSScriptRoot/Verify-Outskirt-Interior.ps1" @api -OnlyPhase $phase -FullDraws -OutputRoot "$OutputRoot/interior"
        }
    } finally { foreach ($name in $settings.Keys) { [Environment]::SetEnvironmentVariable($name,$previous[$name],'Process') } }
}
