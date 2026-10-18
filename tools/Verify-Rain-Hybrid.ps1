[CmdletBinding()]
param(
    [string]$OutputRoot='artifacts/agent-work/rain-quality/r5-hybrid',
    [ValidateSet('all','profiles','contacts','cycle','interior','performance','review')][string]$Stage='all'
)
$ErrorActionPreference='Stop'
$projectRoot=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
Set-Location $projectRoot
$root=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
New-Item -ItemType Directory -Path $root -Force | Out-Null
function Invoke-Oracle([string]$Script,[string[]]$Options) {
    $ErrorActionPreference='Continue'
    try { & py -3.13 "$PSScriptRoot/$Script" @Options; $result=$LASTEXITCODE }
    finally { $ErrorActionPreference='Stop' }
    if ($result -ne 0) { throw "Hybrid oracle failed: $Script" }
}
if ($Stage -in @('all','profiles')) {
    & "$PSScriptRoot/Verify-Rain-Presets.ps1" -OnlyPreset noon -OnlyAspect 16x9 -OutputRoot "$root/matrix"
    & "$PSScriptRoot/Verify-Rain-Presets.ps1" -OnlyPreset night -OnlyProfile heavy -OnlyAspect 16x9 -OutputRoot "$root/night"
    Invoke-Oracle 'verify_rain_hybrid.py' @($root)
}
if ($Stage -in @('all','contacts')) {
    & "$PSScriptRoot/Verify-Rain-Contacts.ps1" -OutputRoot "$root/contacts"
}
if ($Stage -in @('all','cycle')) {
    & "$PSScriptRoot/Verify-Rain-Cycle.ps1" -OutputRoot "$root/cycle"
}
if ($Stage -in @('all','interior')) {
    $values=@{PHLOSION_WORLD_ENVIRONMENT='noon';PHLOSION_WORLD_WEATHER='overcast';PHLOSION_RAIN_PRESET='heavy';
        PHLOSION_WORLD_ENVIRONMENT_TRACE='1';PHLOSION_WORLD_WETNESS_REVIEW_SECONDS='45';PHLOSION_WEATHER_AUDIO_OUTPUT='0'}
    $previous=@{}
    foreach($name in $values.Keys){$previous[$name]=[Environment]::GetEnvironmentVariable($name,'Process')}
    try {
        foreach($name in $values.Keys){[Environment]::SetEnvironmentVariable($name,$values[$name],'Process')}
        foreach($phase in @('entry','returned')) {
            & "$PSScriptRoot/Verify-Outskirt-Interior.ps1" -OnlyPhase $phase -FullDraws -OutputRoot "$root/interior"
        }
    } finally {
        foreach($name in $previous.Keys){[Environment]::SetEnvironmentVariable($name,$previous[$name],'Process')}
    }
    Invoke-Oracle 'verify_rain_presets.py' @("$root/interior",'--interior','--profile','heavy')
}
if ($Stage -in @('all','performance')) {
    foreach ($view in @('field','battle')) {
        foreach ($api in @(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1"))) {
            foreach ($variant in @('off','on')) {
                & "$PSScriptRoot/Verify-SkyWeather.ps1" -OnlyRenderer $api -OnlyHost runtime -OnlyAspect 16x9 -OnlyPreset noon `
                    -WeatherPreset overcast -RainPreset heavy -Performance -Battle:($view -eq 'battle') `
                    -DisableRain:($variant -eq 'off') -OutputRoot "$root/perf/$variant/$view/$api"
            }
        }
    }
    Invoke-Oracle 'verify_rain_hybrid.py' @($root,'--performance')
}
if ($Stage -in @('all','review')) {
    $replay=Join-Path $root 'close-replay.json'
    '{"schema":"phlosion-sdl-replay-v1","events":[{"frame":2,"type":"wheel","y":5},{"frame":8,"type":"mouse","down":true},{"frame":9,"type":"motion","x":35,"y":-12},{"frame":10,"type":"mouse","down":false}]}' |
        Set-Content -LiteralPath $replay -Encoding UTF8
    foreach ($profile in @('light','steady','heavy')) {
        & "$PSScriptRoot/Verify-SkyWeather.ps1" -OnlyPreset noon -OnlyRenderer (@(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1")))[0] -OnlyHost runtime -OnlyAspect 16x9 `
            -WeatherPreset overcast -RainPreset $profile -WetnessReviewSeconds 45 -CaptureFrame 120 `
            -ReplayPath $replay -OutputRoot "$root/close/$profile"
    }
    # Twelve consecutive native samples at 30 Hz, all intervening draws retained.
    foreach ($frame in 96..107) {
        & "$PSScriptRoot/Verify-SkyWeather.ps1" -OnlyPreset noon -OnlyRenderer (@(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1")))[0] -OnlyHost runtime -OnlyAspect 16x9 `
            -WeatherPreset overcast -RainPreset heavy -WetnessReviewSeconds 45 -CaptureFrame ($frame*2) `
            -ReplayPath $replay -OutputRoot "$root/motion/frame-$($frame*2)"
    }
}
