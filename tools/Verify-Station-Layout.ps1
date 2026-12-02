[CmdletBinding()]
param(
    [ValidateSet('all','plan','authoring','views','movement')][string]$Stage='all',
    [string]$OutputRoot='artifacts/station-layout-open/native',
    [switch]$LegacyEditor
)
$ErrorActionPreference='Stop'
if ($Stage -eq 'authoring' -and $LegacyEditor) { throw 'Station authoring verification requires Qt.' }
$root=(Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$output=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
New-Item -ItemType Directory -Force -Path $output | Out-Null
. (Join-Path $PSScriptRoot 'CyberpunkContent.ps1')
$paths=Get-CyberpunkContentPaths -ProjectRoot $root -Configuration RelWithDebInfo -BlockoutRoot (Join-Path $root '.phlosion/outskirt-station/v1')
Copy-Item -LiteralPath (Join-Path $root 'build/RelWithDebInfo/CyberpunkEditorPlugin.dll') -Destination (Join-Path $paths.PluginDirectory 'CyberpunkEditorPlugin.dll') -Force

function Invoke-StationSceneCapture {
    param([string]$Editor, [string[]]$Arguments, [string]$Directory, [int]$ScreenshotFrame)
    New-Item -ItemType Directory -Force -Path $Directory | Out-Null
    $env:PHLOSION_BACKEND_SCREENSHOT_FRAME = "$ScreenshotFrame"
    $env:PHLOSION_BACKEND_SCREENSHOT_PATH = Join-Path $Directory 'editor.png'
    $started = [DateTime]::UtcNow
    try {
        $ErrorActionPreference = 'Continue'
        & $Editor @Arguments "--state-directory=$Directory/state" "--metrics-output=$Directory/metrics.json" *> "$Directory/editor.log"
        $nativeExit = $LASTEXITCODE
    } finally { $ErrorActionPreference = 'Stop' }
    if ($nativeExit -ne 0) { throw "Layout scene exited $nativeExit. See $Directory/editor.log" }
    foreach ($file in 'editor.png', 'metrics.json') {
        $artifact = Get-Item -LiteralPath (Join-Path $Directory $file) -ErrorAction SilentlyContinue
        if (!$artifact -or $artifact.LastWriteTimeUtc -lt $started) {
            throw "Missing or stale layout evidence: $Directory/$file"
        }
    }
    Get-Content -LiteralPath "$Directory/metrics.json" -Raw | ConvertFrom-Json
}

if ($Stage -in @('all','plan','authoring')) {
    $editor = if ($LegacyEditor) {
        Join-Path $paths.EngineRoot 'build-presentation/RelWithDebInfo/PhlosionEditor.exe'
    } else {
        Join-Path $paths.EngineRoot 'build/RelWithDebInfo/qt-editor/PhlosionQtEditor.exe'
    }
    if (!(Test-Path -LiteralPath $editor -PathType Leaf)) { throw "Build the requested editor first. Expected $editor" }
    $layoutPath = Join-Path $root 'config/scenes/outskirt_station_layout.json'
    $layout = Get-Content -LiteralPath $layoutPath -Raw | ConvertFrom-Json
    $layoutHash = (Get-FileHash -LiteralPath $layoutPath).Hash
    $expectedHandles = 2 + @($layout.boundary).Count
    $inputs=Get-CyberpunkBattleEnvironment -Paths $paths -BattleRules
    $inputs.PHLOSION_EXPLORATION_CASE='outskirt-encounter'
    $inputs.PHLOSION_EXPLORATION_AUTOMATION='1'
    $inputs.PHLOSION_BATTLE_AUDIO_OUTPUT='0'
    $inputs.PHLOSION_WEATHER_AUDIO_OUTPUT='0'
    $inputs.PHLOSION_RAIN_STYLE='hybrid-experiment'
    $inputs.PHLOSION_WEATHER_AUDIO_STYLE='cp2077'
    $inputs.PHLOSION_WORLD_ENVIRONMENT='noon'
    $inputs.PHLOSION_WORLD_WEATHER='clear'
    $inputs.PHLOSION_EDITOR_LOCATIONS_JSON=Join-Path $root '.phlosion/editor/outskirt-locations.json'
    $inputs.PHLOSION_MODEL_PROBE_ROOT=$paths.ModelProbeRoot
    $inputs.PHLOSION_FIELD_UI_ROOT=$paths.FieldUiRoot
    $inputs.PHLOSION_FIELD_PROFILE_JSON=Join-Path $root 'config/scenes/outskirt_field_menu.json'
    $inputs.PHLOSION_BACKEND_SCREENSHOT_FRAME='5'
    $inputs.PHLOSION_BACKEND_SCREENSHOT_PATH=''
    $inputs.PHLOSION_BACKEND_SCREENSHOT_DEFER='0'
    $saved=@{}
    Push-Location $paths.EngineRoot
    try {
        foreach($key in $inputs.Keys) {$saved[$key]=[Environment]::GetEnvironmentVariable($key,'Process');[Environment]::SetEnvironmentVariable($key,$inputs[$key],'Process')}
        foreach($api in @(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1"))) {
            $arguments = @("--project=$root/phlosion.project.json", "--renderer=$api", '--hidden', '--scene=fixture/scene',
                '--fixed-delta=0.016666667')
            if (!$LegacyEditor) { $arguments += '--viewport-size=1280x720' }
            if ($Stage -ne 'authoring') {
                $env:PHLOSION_EDITOR_LOCATIONS_JSON = $inputs.PHLOSION_EDITOR_LOCATIONS_JSON
                $dir = Join-Path $output "plan-$api"
                $metrics = Invoke-StationSceneCapture $editor ($arguments + '--frames=7') $dir 5
                $objects = @($metrics.project.editor_contents.layout_objects)
                if ($metrics.renderer.backend -ne $api -or !$metrics.capture.hidden -or
                    (!$LegacyEditor -and $metrics.capture.host -ne 'qt') -or $objects.Count -ne $expectedHandles -or
                    @($objects | Where-Object { !$_.viewport_visible -or $_.viewport_mask -ne 1 }).Count) {
                    throw "Unexpected editor host or layout handles: $dir/metrics.json"
                }
                Write-Output "PASS ${api}: overhead scene with $expectedHandles editable handles"
            }
            if ($LegacyEditor -or $Stage -eq 'plan') { continue }

            $dir = Join-Path $output "authoring-$api"
            New-Item -ItemType Directory -Force -Path $dir | Out-Null
            $layoutCopy = Join-Path $dir 'station-layout.json'
            Copy-Item -LiteralPath $layoutPath -Destination $layoutCopy -Force
            $locations = Get-Content -LiteralPath $inputs.PHLOSION_EDITOR_LOCATIONS_JSON -Raw | ConvertFrom-Json
            $location = $locations.locations.'fixture/scene'
            $encounter = Get-Content -LiteralPath $location.encounter -Raw | ConvertFrom-Json
            $encounter.layout = 'station-layout.json'
            $location.encounter = Join-Path $dir 'encounter.json'
            $encounter | ConvertTo-Json -Depth 20 | Set-Content -Encoding UTF8 -LiteralPath $location.encounter
            $env:PHLOSION_EDITOR_LOCATIONS_JSON = Join-Path $dir 'locations.json'
            $locations | ConvertTo-Json -Depth 20 | Set-Content -Encoding UTF8 -LiteralPath $env:PHLOSION_EDITOR_LOCATIONS_JSON

            $point = $layout.boundary[0]
            $beforeX = $point.position[0]
            $afterX = $beforeX + 0.5
            $steps = @(
                @{frame=0; op='inspect'; object=$point.id},
                @{frame=1; op='preview'; object=$point.id; translation=@($afterX, 0.3, $point.position[1])},
                @{frame=2; op='inspect'; object=$point.id},
                @{frame=3; op='cancel'},
                @{frame=4; op='inspect'; object=$point.id},
                @{frame=5; op='preview'; object=$point.id; translation=@($afterX, 0.3, $point.position[1])},
                @{frame=6; op='commit'},
                @{frame=7; op='inspect'; object=$point.id},
                @{frame=8; op='undo'},
                @{frame=9; op='inspect'; object=$point.id},
                @{frame=10; op='redo'},
                @{frame=11; op='inspect'; object=$point.id}
            )
            $script = Join-Path $dir 'steps.json'
            @{schema='phlosion-scene-transform-script-v1'; steps=$steps} |
                ConvertTo-Json -Depth 6 | Set-Content -Encoding UTF8 -LiteralPath $script
            $metrics = Invoke-StationSceneCapture $editor ($arguments + @('--frames=13', "--scene-transform-script=$script")) $dir 11
            $observations = @($metrics.capture.scene_transform_inspections)
            $expected = @($beforeX, $afterX, $beforeX, $afterX, $beforeX, $afterX)
            if ($metrics.renderer.backend -ne $api -or $metrics.capture.host -ne 'qt' -or
                $observations.Count -ne $expected.Count) { throw "Missing station authoring evidence: $dir/metrics.json" }
            for ($index=0; $index -lt $expected.Count; $index++) {
                $actual = $observations[$index]
                if ($actual.id -ne $point.id -or $actual.translation[0] -ne $expected[$index] -or
                    $actual.translation[2] -ne $point.position[1]) { throw "Unexpected station edit at observation $index in $dir" }
            }

            $savedLayout = Get-Content -LiteralPath $layoutCopy -Raw | ConvertFrom-Json
            if ($savedLayout.boundary[0].position[0] -ne $afterX -or (Get-FileHash -LiteralPath $layoutPath).Hash -ne $layoutHash) {
                throw "Station edit did not persist to the disposable layout copy: $layoutCopy"
            }
            $reopenScript = Join-Path $dir 'reopen.json'
            @{schema='phlosion-scene-transform-script-v1'; steps=@(@{frame=0; op='inspect'; object=$point.id})} |
                ConvertTo-Json -Depth 6 | Set-Content -Encoding UTF8 -LiteralPath $reopenScript
            $reopened = Invoke-StationSceneCapture $editor ($arguments + @('--frames=4', "--scene-transform-script=$reopenScript")) (Join-Path $dir 'reopened') 2
            $reopenedPoint = @($reopened.capture.scene_transform_inspections)[0]
            if ($reopenedPoint.id -ne $point.id -or $reopenedPoint.translation[0] -ne $afterX) {
                throw "Station scene did not reopen with the saved position: $dir/reopened/metrics.json"
            }
            Write-Output "PASS ${api}: preview, cancel, save, undo, redo and reopen copied station layout"
        }
    } finally {Pop-Location;foreach($key in $saved.Keys) {[Environment]::SetEnvironmentVariable($key,$saved[$key],'Process')}}
}
$common=@{OutskirtStation=$true;OnlyPreset='noon';OnlyAspect='16x9';RainStyle='hybrid-experiment';CameraPitch=.18;LegacyEditor=$LegacyEditor}
if($Stage -in @('all','views')) {
    & "$PSScriptRoot/Verify-SkyWeather.ps1" @common -OutputRoot "$output/field"
    & "$PSScriptRoot/Verify-SkyWeather.ps1" @common -Battle -OutputRoot "$output/battle"
}
if($Stage -in @('all','movement')) {
    $previousUiRoot=[Environment]::GetEnvironmentVariable('PHLOSION_FIELD_UI_ROOT','Process')
    $env:PHLOSION_FIELD_UI_ROOT=$paths.FieldUiRoot
    try {
    # Start in the forecourt; the south exit crosses the road before the battle ground.
    $exitReplay=@{schema='phlosion-sdl-replay-v1';events=@(
        @{frame=2;type='key';key='S';down=$true},
        @{frame=2;type='key';key='Left Shift';down=$true},
        @{frame=186;type='key';key='S';down=$false},
        @{frame=186;type='key';key='Left Shift';down=$false})}
    $exitReplay | ConvertTo-Json -Depth 6 | Set-Content -Encoding utf8 "$output/exit-replay.json"
    & "$PSScriptRoot/Verify-SkyWeather.ps1" @common -ReplayPath "$output/exit-replay.json" -CaptureFrame 210 -OutputRoot "$output/exit"
    $eastReplay=@{schema='phlosion-sdl-replay-v1';events=@(
        @{frame=2;type='key';key='D';down=$true},
        @{frame=2;type='key';key='Left Shift';down=$true},
        @{frame=355;type='key';key='D';down=$false},
        @{frame=355;type='key';key='Left Shift';down=$false})}
    $eastReplay | ConvertTo-Json -Depth 6 | Set-Content -Encoding utf8 "$output/east-replay.json"
    & "$PSScriptRoot/Verify-SkyWeather.ps1" @common -ReplayPath "$output/east-replay.json" -CaptureFrame 370 -OutputRoot "$output/east"
    } finally {[Environment]::SetEnvironmentVariable('PHLOSION_FIELD_UI_ROOT',$previousUiRoot,'Process')}
}
