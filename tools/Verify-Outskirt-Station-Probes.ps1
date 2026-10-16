[CmdletBinding()]
param(
    [string]$OutputRoot = 'artifacts/agent-work/outskirt-station/probes',
    [ValidateSet('opengl','vulkan','d3d12')][string]$OnlyRenderer = '',
    [ValidateSet('runtime','editor')][string]$OnlyHost = '',
    [ValidateSet('pump','door','wall','shelter','lit','unlit','returned','roof-camera')][string]$OnlyProbe = ''
)
$ErrorActionPreference = 'Stop'
$projectRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$OutputRoot = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
New-Item -ItemType Directory -Path $OutputRoot -Force | Out-Null
$source = Join-Path $projectRoot '.phlosion/outskirt-station/v1/encounter.json'
$walk = Join-Path $OutputRoot 'walk-replay.json'
'{"schema":"phlosion-sdl-replay-v1","events":[{"frame":5,"type":"key","key":"W","down":true},{"frame":165,"type":"key","key":"W","down":false}]}' | Set-Content -LiteralPath $walk
$positions = @{pump=@(-13.9,.9,-17); door=@(4.2,.9,-18); wall=@(-2,.9,-18); shelter=@(-16,.9,-24); lit=@(-16,.9,-14); unlit=@(-16,.9,-14); 'roof-camera'=@(-16,.9,-24)}
$probes = if ($OnlyProbe) { @($OnlyProbe) } else { @('pump','door','wall','shelter','lit','unlit','returned','roof-camera') }
foreach ($probe in $probes) {
    $options = @{OutskirtStation=$true; OnlyPreset='noon'; OnlyAspect='16x9'; CameraPitch=.32; CaptureFrame=180; OutputRoot=(Join-Path $OutputRoot $probe)}
    if ($OnlyRenderer) { $options.OnlyRenderer=$OnlyRenderer }
    if ($OnlyHost) { $options.OnlyHost=$OnlyHost }
    if ($probe -ne 'returned') {
        $scene=Get-Content -LiteralPath $source -Raw | ConvertFrom-Json
        # These probes deliberately override the normal editable field spawn.
        $scene.PSObject.Properties.Remove('layout')
        $scene.wes_spawn=$positions[$probe]
        $scenePath=Join-Path $OutputRoot "$probe-encounter.json"
        $scene | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath $scenePath
        $options.StationEncounter=$scenePath
    }
    if ($probe -in @('pump','door','wall')) { $options.ReplayPath=$walk }
    if ($probe -eq 'shelter') {
        $options.OnlyPreset='night'; $options.WeatherPreset='overcast'; $options.RainPreset='heavy'
        $options.CaptureWeatherAudio=$true; $options.WetnessReviewSeconds=45
    }
    if ($probe -in @('lit','unlit')) { $options.OnlyPreset='night'; $options.CaptureFrame=24 }
    if ($probe -eq 'roof-camera') { $options.CameraPitch=1.1; $options.CaptureFrame=24 }
    if ($probe -eq 'unlit') { $options.DisableNightLights=$true }
    if ($probe -eq 'returned') {
        $options.ReplayPath=Join-Path $projectRoot 'tests/outskirt_battle_rules_replay.json'
        $options.RulesOverride=Join-Path $projectRoot 'tests/fixtures/legacy_battle_rules.json'
        $options.CaptureFrame=1857
    }
    & (Join-Path $PSScriptRoot 'Verify-SkyWeather.ps1') @options
}
if (!$OnlyProbe) {
    $oracleOptions = @()
    if ($OnlyRenderer) { $oracleOptions += @('--only-renderer',$OnlyRenderer) }
    if ($OnlyHost) { $oracleOptions += @('--only-host',$OnlyHost) }
    & py -3.13 (Join-Path $PSScriptRoot 'verify_outskirt_station_probes.py') $OutputRoot @oracleOptions
    if ($LASTEXITCODE -ne 0) { throw 'Detailed station movement/light/shelter/return oracle failed' }
}
