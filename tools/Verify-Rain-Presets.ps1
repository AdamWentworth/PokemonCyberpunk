[CmdletBinding()]
param([string]$OutputRoot='artifacts/agent-work/rain-quality/r1-presets',
    [ValidateSet('noon','sunset','night')][string]$OnlyPreset='',
    [ValidateSet('light','steady','heavy')][string]$OnlyProfile='',
    [ValidateSet('opengl','vulkan','d3d12')][string]$OnlyRenderer='',
    [ValidateSet('field','battle')][string]$OnlyView='',
    [ValidateSet('16x9','21x9')][string]$OnlyAspect='',
    [switch]$SkipIntermediateDraws)
$ErrorActionPreference='Stop'
if ($SkipIntermediateDraws) { throw 'Drop-contact qualification requires every draw to retain splash lifetimes' }
$output=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
[string[]]$profiles=if ($OnlyProfile) { @($OnlyProfile) } else { @('light','steady','heavy') }
$options=@{}
if ($OnlyRenderer) { $options.OnlyRenderer=$OnlyRenderer }
if ($OnlyAspect) { $options.OnlyAspect=$OnlyAspect }
[string[]]$times=if ($OnlyPreset) { @($OnlyPreset) } else { @('noon','sunset','night') }
[string[]]$views=if ($OnlyView) { @($OnlyView) } else { @('field','battle') }
foreach ($view in $views) {
    $frame=120
    if ($OnlyRenderer) {
        $replayDirectory=Join-Path $output "replays/$OnlyRenderer"
        New-Item -ItemType Directory -Force -Path $replayDirectory | Out-Null
        $options.ReplayPath=Join-Path $replayDirectory "$view.json"
        if ($view -eq 'battle') {
            $replay=Get-Content "$PSScriptRoot/../tests/outskirt_encounter_controls_replay.json" -Raw | ConvertFrom-Json
            $replay.events=@($replay.events | Where-Object { $_.frame -lt 70 })
            $replay | ConvertTo-Json -Depth 8 | Set-Content -Encoding UTF8 -LiteralPath $options.ReplayPath
        } else { '{"schema":"phlosion-sdl-replay-v1","events":[]}' | Set-Content -Encoding UTF8 -LiteralPath $options.ReplayPath }
    }
    foreach ($profile in $profiles) {
        foreach ($time in $times) {
            & "$PSScriptRoot/Verify-SkyWeather.ps1" -WeatherPreset overcast -RainPreset $profile -OnlyPreset $time `
                -CaptureFrame $frame -Battle:($view -eq 'battle') -SkipIntermediateDraws:($SkipIntermediateDraws -and $view -eq 'field') `
                -OutputRoot "$output/$view/$profile" @options
        }
    }
    foreach ($time in $times) {
        & "$PSScriptRoot/Verify-SkyWeather.ps1" -WeatherPreset clear -RainPreset steady -OnlyPreset $time `
            -CaptureFrame $frame -Battle:($view -eq 'battle') -SkipIntermediateDraws:($SkipIntermediateDraws -and $view -eq 'field') `
            -OutputRoot "$output/$view/dry" @options
    }
}
if ($OnlyRenderer -or $OnlyView) { return }
$ErrorActionPreference='Continue'
try {
    $aspectOptions=if ($OnlyAspect) { @('--aspects',$OnlyAspect) } else { @() }
    & py -3.13 "$PSScriptRoot/verify_rain_presets.py" $output --times @times --profiles @profiles @aspectOptions
    $code=$LASTEXITCODE
} finally { $ErrorActionPreference='Stop' }
if ($code -ne 0) { throw 'Rain preset qualification failed; see retained captures.' }
