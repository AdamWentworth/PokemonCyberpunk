[CmdletBinding()]
param(
    [ValidateSet('all','plan','views','movement')][string]$Stage='all',
    [string]$OutputRoot='artifacts/station-layout-open/native',
    [switch]$LegacyEditor
)
$ErrorActionPreference='Stop'
$root=(Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$output=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
New-Item -ItemType Directory -Force -Path $output | Out-Null
. (Join-Path $PSScriptRoot 'CyberpunkContent.ps1')
$paths=Get-CyberpunkContentPaths -ProjectRoot $root -Configuration RelWithDebInfo -BlockoutRoot (Join-Path $root '.phlosion/outskirt-station/v1')
Copy-Item -LiteralPath (Join-Path $root 'build/RelWithDebInfo/CyberpunkEditorPlugin.dll') -Destination (Join-Path $paths.PluginDirectory 'CyberpunkEditorPlugin.dll') -Force
if ($Stage -in @('all','plan')) {
    $editor = if ($LegacyEditor) {
        Join-Path $paths.EngineRoot 'build-presentation/RelWithDebInfo/PhlosionEditor.exe'
    } else {
        Join-Path $paths.EngineRoot 'build/RelWithDebInfo/qt-editor/PhlosionQtEditor.exe'
    }
    if (!(Test-Path -LiteralPath $editor -PathType Leaf)) { throw "Build the requested editor first. Expected $editor" }
    $layout = Get-Content -LiteralPath (Join-Path $root 'config/scenes/outskirt_station_layout.json') -Raw | ConvertFrom-Json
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
            $dir=Join-Path $output "plan-$api"
            New-Item -ItemType Directory -Force -Path $dir | Out-Null
            $env:PHLOSION_BACKEND_SCREENSHOT_PATH=Join-Path $dir 'editor.png'
            $arguments = @("--project=$root/phlosion.project.json", "--renderer=$api", '--hidden', '--scene=fixture/scene',
                '--frames=7', '--fixed-delta=0.016666667', "--state-directory=$dir/state", "--metrics-output=$dir/metrics.json")
            if (!$LegacyEditor) { $arguments += '--viewport-size=1280x720' }
            $started = [DateTime]::UtcNow
            try {
                $ErrorActionPreference = 'Continue'
                & $editor @arguments *> "$dir/editor.log"
                $nativeExit = $LASTEXITCODE
            } finally { $ErrorActionPreference = 'Stop' }
            if ($nativeExit -ne 0) { throw "Layout plan exited $nativeExit. See $dir/editor.log" }
            foreach ($file in 'editor.png', 'metrics.json') {
                $artifact = Get-Item -LiteralPath (Join-Path $dir $file) -ErrorAction SilentlyContinue
                if (!$artifact -or $artifact.LastWriteTimeUtc -lt $started) { throw "Missing or stale layout evidence: $dir/$file" }
            }
            $metrics=Get-Content -Raw "$dir/metrics.json" | ConvertFrom-Json
            $objects=@($metrics.project.editor_contents.layout_objects)
            if ($metrics.renderer.backend -ne $api -or !$metrics.capture.hidden -or
                (!$LegacyEditor -and $metrics.capture.host -ne 'qt') -or $objects.Count -ne $expectedHandles -or
                @($objects | Where-Object { !$_.viewport_visible -or $_.viewport_mask -ne 1 }).Count) {
                throw "Unexpected editor host or layout handles: $dir/metrics.json"
            }
            Write-Output "PASS ${api}: overhead scene with $expectedHandles editable handles"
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
