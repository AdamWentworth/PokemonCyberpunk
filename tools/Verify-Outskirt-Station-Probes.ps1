[CmdletBinding()]
param(
    [string]$OutputRoot = 'artifacts/agent-work/outskirt-station/probes',
    [string]$VfxLibraryRoot,
    [ValidateSet('vulkan','d3d12')][string]$OnlyRenderer = '',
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
# Walk perpendicular to the inner face of pump 3 and the west face of the stand.
$positions = @{pump=@(3.67,.9,-14.31); door=@(6.25,.9,4.05); wall=@(6.25,.9,-2);
    shelter=@(3.5,.9,-16.75); lit=@(.08,.9,-7.35); unlit=@(.08,.9,-7.35); 'roof-camera'=@(3.5,.9,-16.75)}
$angles = @{pump=-110; door=-90; wall=-90; shelter=-20; lit=-20; unlit=-20; 'roof-camera'=-20}
$probes = if ($OnlyProbe) { @($OnlyProbe) } else { @('pump','door','wall','shelter','lit','unlit','returned','roof-camera') }
foreach ($probe in $probes) {
    $options = @{OutskirtStation=$true; OnlyPreset='noon'; OnlyAspect='16x9'; CameraPitch=.32; CaptureFrame=180; OutputRoot=(Join-Path $OutputRoot $probe)}
    if ($OnlyRenderer) { $options.OnlyRenderer=$OnlyRenderer }
    if ($VfxLibraryRoot) { $options.VfxLibraryRoot=$VfxLibraryRoot }
    if ($OnlyHost) { $options.OnlyHost=$OnlyHost }
    if ($probe -ne 'returned') {
        $scene=Get-Content -LiteralPath $source -Raw | ConvertFrom-Json
        # These probes deliberately override the normal editable field spawn.
        if ($probe -eq 'door') {
            # Keep the real hinge, room and camera zones in this traversal.
            $layout = Get-Content -LiteralPath (Join-Path $projectRoot 'config/scenes/outskirt_station_layout.json') -Raw | ConvertFrom-Json
            $start = @{offset=@(($positions.door[0]-$layout.field_center[0]-1),($positions.door[2]-$layout.field_center[1])); yaw_degrees=0}
            $layout | Add-Member -NotePropertyName player_start -NotePropertyValue $start -Force
            $scene.layout = 'door-layout.json'
            $layout | ConvertTo-Json -Depth 20 | Set-Content -LiteralPath (Join-Path $OutputRoot $scene.layout) -Encoding utf8
        } else {
            $scene.PSObject.Properties.Remove('layout')
            $scene.wes_spawn=$positions[$probe]
        }
        $options.CameraYaw=$angles[$probe]*[Math]::PI/180
        $scenePath=Join-Path $OutputRoot "$probe-encounter.json"
        $scene | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath $scenePath
        $options.StationEncounter=$scenePath
    }
    if ($probe -in @('pump','door','wall')) { $options.ReplayPath=$walk }
    if ($probe -eq 'shelter') {
        # Keep the camera listener under the six-metre half-span.
        $options.CameraDistance=4
        $options.OnlyPreset='night'; $options.WeatherPreset='overcast'; $options.RainPreset='heavy'
        $options.CaptureWeatherAudio=$true; $options.WetnessReviewSeconds=45
    }
    if ($probe -in @('lit','unlit')) { $options.OnlyPreset='night'; $options.CaptureFrame=24 }
    if ($probe -eq 'roof-camera') { $options.CameraPitch=1.1; $options.CaptureFrame=24 }
    if ($probe -eq 'unlit') { $options.DisableNightLights=$true }
    if ($probe -eq 'returned') {
        $options.ReplayPath=Join-Path $projectRoot 'tests/outskirt_battle_rules_replay.json'
        $options.RulesOverride=Join-Path $projectRoot 'tests/fixtures/legacy_battle_rules.json'
        # Match the battle-returned phase of Verify-Outskirt-Encounter after the victory confirm.
        $options.CaptureFrame=3306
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
