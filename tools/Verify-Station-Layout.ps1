[CmdletBinding()]
param(
    [ValidateSet('all','plan','authoring','attachments','batch','views','movement')][string]$Stage='all',
    [string]$OutputRoot='artifacts/station-layout-open/native',
    [string]$BuildDirectory,
    [string]$VfxLibraryRoot,
    [switch]$LegacyEditor
)
$ErrorActionPreference='Stop'
if ($Stage -in @('authoring','attachments','batch') -and $LegacyEditor) { throw 'Station authoring verification requires Qt.' }
if ($BuildDirectory -and $Stage -notin @('plan','authoring','attachments','batch')) {
    throw 'BuildDirectory applies to the plan, authoring, attachments and batch stages.'
}
$root=(Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$output=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
New-Item -ItemType Directory -Force -Path $output | Out-Null
. (Join-Path $PSScriptRoot 'CyberpunkContent.ps1')
$paths=Get-CyberpunkContentPaths -ProjectRoot $root -Configuration RelWithDebInfo -BlockoutRoot (Join-Path $root '.phlosion/outskirt-station/v1') -VfxLibraryRoot $VfxLibraryRoot
$build = if ($BuildDirectory) { (Resolve-Path -LiteralPath $BuildDirectory).Path } else { Join-Path $root 'build' }
$bin = Join-Path $build 'RelWithDebInfo'
$paths.GamePlugin = Join-Path $bin 'CyberpunkBattleVfx.dll'
$paths.RulesPlugin = Join-Path $bin 'CyberpunkBattleRules.dll'
Copy-Item -LiteralPath (Join-Path $bin 'CyberpunkEditorPlugin.dll') -Destination (Join-Path $paths.PluginDirectory 'CyberpunkEditorPlugin.dll') -Force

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

function Test-StationTransformBatch {
    param([string]$Terminal, [string]$Project, [string]$Editor, [string[]]$Arguments,
        [string]$Directory, [string]$LayoutCopy, $Layout, [string]$Api)
    $beforeHash = (Get-FileHash -LiteralPath $LayoutCopy).Hash
    $objects = @($Layout.boundary | Select-Object -First 2)
    $edits = @($objects | ForEach-Object {
        @{object=$_.id;translation=@(($_.position[0]+0.5),0.3,$_.position[1]);expect=@{translation=@($_.position[0],0.3,$_.position[1])}}
    })
    $script = Join-Path $Directory 'batch.json'
    $document = @{schema='phlosion-scene-transform-script-v1'; project_id='pokemon-cyberpunk'; scene_id='fixture/scene'}
    $document.steps = @(@{frame=0;op='apply_batch';edits=@($edits[0],
        @{object=$edits[1].object;translation=@(150,0.3,150)})})
    $document | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $script -Encoding UTF8
    $rejectedLog = Join-Path $Directory 'rejected.log'
    try {
        $ErrorActionPreference = 'Continue'
        & $Terminal "--project=$Project" --scene=fixture/scene "--script=$script" --write *> $rejectedLog
        $nativeExit = $LASTEXITCODE
    } finally { $ErrorActionPreference = 'Stop' }
    if ($nativeExit -ne 1 -or (Get-FileHash -LiteralPath $LayoutCopy).Hash -ne $beforeHash -or
        !(Select-String -LiteralPath $rejectedLog -SimpleMatch 'Scene transform script frame 0')) {
        throw "Invalid station batch did not fail without writing: $rejectedLog"
    }

    $baseline = Join-Path $Directory 'baseline'
    $null = Invoke-StationSceneCapture $Editor ($Arguments + '--frames=6') $baseline 2
    $document.steps = @(
        @{frame=0;op='preview_batch';edits=$edits},
        @{frame=3;op='cancel'},
        @{frame=4;op='inspect';object=$objects[0].id},
        @{frame=5;op='inspect';object=$objects[1].id}
    )
    $document | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $script -Encoding UTF8
    $preview = Join-Path $Directory 'preview'
    $metrics = Invoke-StationSceneCapture $Editor ($Arguments + @('--frames=6', "--scene-transform-script=$script")) $preview 2
    $actual = @($metrics.capture.scene_transform_inspections)
    if ($metrics.renderer.backend -ne $Api -or $metrics.capture.host -ne 'qt' -or $actual.Count -ne 4 -or
        (Get-FileHash -LiteralPath $LayoutCopy).Hash -ne $beforeHash -or
        (Get-FileHash -LiteralPath "$preview/editor.png").Hash -eq (Get-FileHash -LiteralPath "$baseline/editor.png").Hash) {
        throw "Station batch preview did not render a draft without writing: $preview"
    }
    for ($index=0; $index -lt $actual.Count; $index++) {
        $object = $objects[$index % 2]
        $x = $object.position[0] + $(if ($index -lt 2) { 0.5 } else { 0 })
        if ($actual[$index].id -ne $object.id -or $actual[$index].translation[0] -ne $x -or
            $actual[$index].translation[2] -ne $object.position[1]) {
            throw "Unexpected station preview state at observation $index in $preview"
        }
    }

    $document.steps = @(
        @{frame=0;op='apply_batch';edits=$edits},
        @{frame=1;op='inspect';object=$objects[0].id},
        @{frame=2;op='inspect';object=$objects[1].id},
        @{frame=3;op='undo'},
        @{frame=4;op='inspect';object=$objects[0].id},
        @{frame=5;op='inspect';object=$objects[1].id},
        @{frame=6;op='redo'},
        @{frame=7;op='inspect';object=$objects[0].id},
        @{frame=8;op='inspect';object=$objects[1].id}
    )
    $document | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $script -Encoding UTF8
    $metrics = Invoke-StationSceneCapture $Editor ($Arguments + @('--frames=10', "--scene-transform-script=$script")) $Directory 8
    $actual = @($metrics.capture.scene_transform_inspections)
    if ($metrics.renderer.backend -ne $Api -or $metrics.capture.host -ne 'qt' -or $actual.Count -ne 6) {
        throw "Missing station batch evidence: $Directory/metrics.json"
    }
    for ($index=0; $index -lt $actual.Count; $index++) {
        $object = $objects[$index % 2]
        $x = $object.position[0] + $(if ($index -in 2,3) { 0 } else { 0.5 })
        if ($actual[$index].id -ne $object.id -or $actual[$index].translation[0] -ne $x -or
            $actual[$index].translation[2] -ne $object.position[1]) {
            throw "Unexpected station batch state at observation $index in $Directory"
        }
    }
    $savedLayout = Get-Content -LiteralPath $LayoutCopy -Raw | ConvertFrom-Json
    for ($index=0; $index -lt $objects.Count; $index++) {
        if ($savedLayout.boundary[$index].position[0] -ne $edits[$index].translation[0]) {
            throw "Station batch did not persist: $LayoutCopy"
        }
    }
    Write-Output "PASS ${Api}: invalid batch rejected, then Qt previewed, discarded, saved and undid/redid two edits together"
}

if ($Stage -in @('all','plan','authoring','attachments','batch')) {
    $editor = if ($LegacyEditor) {
        Join-Path $paths.EngineRoot 'build-presentation/RelWithDebInfo/PhlosionEditor.exe'
    } else {
        Join-Path $paths.EngineRoot 'build/RelWithDebInfo/qt-editor/PhlosionQtEditor.exe'
    }
    if (!(Test-Path -LiteralPath $editor -PathType Leaf)) { throw "Build the requested editor first. Expected $editor" }
    $layoutPath = Join-Path $root 'config/scenes/outskirt_station_layout.json'
    $layout = Get-Content -LiteralPath $layoutPath -Raw | ConvertFrom-Json
    $layoutHash = (Get-FileHash -LiteralPath $layoutPath).Hash
    $requiredVisible = 2 + @($layout.boundary).Count
    $expectedIds = @('arena','field') + @($layout.boundary | ForEach-Object id) +
        @($layout.marker_posts | Where-Object { $_ } | ForEach-Object id) +
        @($layout.placed_props | Where-Object { $_ } | ForEach-Object id) +
        @($layout.scene_actors | Where-Object { $_ } | ForEach-Object id)
    $sourceLinks = [ordered]@{
        'outskirt/fuel-canopy' = 'station/fuel-canopy'
        'outskirt/fuel-pump-1' = 'station/fuel-pump'
        'outskirt/fuel-pump-2' = 'station/fuel-pump'
        'outskirt/fuel-pump-3' = 'station/fuel-pump'
        'outskirt/fuel-pump-4' = 'station/fuel-pump'
        'outskirt/pump-island-1' = 'station/pump-island'
        'outskirt/pump-island-2' = 'station/pump-island'
    }
    $exteriorIds = Get-Content -LiteralPath (Join-Path $root 'tests/editor/outskirt_exterior_ids.json') -Raw | ConvertFrom-Json
    foreach ($id in $exteriorIds) { $sourceLinks["outskirt/$id"] = "station/$id" }
    $expectedIds += @($sourceLinks.Keys)
    $expectedIds += @('outskirt/player-start','outskirt/willie-start','outskirt/wes','outskirt/willie')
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
            if ($Stage -notin @('authoring','attachments','batch')) {
                $env:PHLOSION_EDITOR_LOCATIONS_JSON = $inputs.PHLOSION_EDITOR_LOCATIONS_JSON
                $dir = Join-Path $output "plan-$api"
                $plan = @('--frames=7','--scene-camera-position=0,70,-5','--scene-camera-target=0,0,-6.5')
                $metrics = Invoke-StationSceneCapture $editor ($arguments + $plan) $dir 5
                # The outliner also exposes lighting, battle, collision and dressing rows.
                $rows = @($metrics.project.editor_contents.layout_objects)
                $objects = @($rows | Select-Object -First $expectedIds.Count)
                if ($metrics.renderer.backend -ne $api -or !$metrics.capture.hidden -or
                    @($rows | Group-Object id | Where-Object Count -gt 1).Count -or
                    (!$LegacyEditor -and $metrics.capture.host -ne 'qt') -or $objects.Count -ne $expectedIds.Count -or
                    @(Compare-Object $expectedIds @($objects | ForEach-Object id) -SyncWindow 0).Count -or
                    @($objects | Where-Object { $_.viewport_mask -ne 1 }).Count -or
                    @($objects | Select-Object -First $requiredVisible | Where-Object { !$_.viewport_visible }).Count) {
                    throw "Unexpected editor host or layout handles: $dir/metrics.json"
                }
                if (!$LegacyEditor) {
                    foreach ($object in $objects) {
                        if ($sourceLinks.Contains($object.id) -and $object.prefab_asset_id -ne $sourceLinks[$object.id]) {
                            throw "Unexpected source asset for $($object.id): $dir/metrics.json"
                        }
                    }
                }
                Write-Output "PASS ${api}: overhead scene with $($expectedIds.Count) handles, including $($sourceLinks.Count) station meshes"
            }
            if ($LegacyEditor -or $Stage -eq 'plan') { continue }

            $dir = Join-Path $output "$(if ($Stage -eq 'all') {'authoring'} else {$Stage})-$api"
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

            if ($Stage -eq 'batch') {
                $terminal = Join-Path $paths.EngineRoot 'build/RelWithDebInfo/PhlosionSceneEdit.exe'
                Test-StationTransformBatch $terminal "$root/phlosion.project.json" $editor $arguments $dir $layoutCopy $layout $api
                if ((Get-FileHash -LiteralPath $layoutPath).Hash -ne $layoutHash) {
                    throw "The source station layout changed: $layoutPath"
                }
                continue
            }

            $attachments = $Stage -eq 'attachments'
            $tolerance = if ($attachments) { .00001 } else { 0 }
            if ($attachments) {
                $point = $layout.scene_actors | Where-Object id -eq 'actor/stand-market-antidote-1'
                $support = $layout.scene_actors | Where-Object id -eq 'actor/stand-market-island'
                if (!$support -or $point.attached_to -ne $support.id) { throw 'Expected a stocked market island' }
                $editId = $support.id
                $move = @($($support.position[0] + 0.025), $support.position[1], $support.position[2])
                $afterX = $point.position[0] + 0.025
                $expectedZ = $point.position[2]
            } else {
                $point = $layout.boundary[0]
                $editId = $point.id
                $afterX = $point.position[0] + 0.5
                $move = @($afterX, 0.3, $point.position[1])
                $expectedZ = $point.position[1]
            }
            $beforeX = $point.position[0]
            $steps = @(
                @{frame=0; op='inspect'; object=$point.id},
                @{frame=1; op='preview'; object=$editId; translation=$move},
                @{frame=2; op='inspect'; object=$point.id},
                @{frame=3; op='cancel'},
                @{frame=4; op='inspect'; object=$point.id},
                @{frame=5; op='preview'; object=$editId; translation=$move},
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
                if ($actual.id -ne $point.id -or [Math]::Abs($actual.translation[0] - $expected[$index]) -gt $tolerance -or
                    [Math]::Abs($actual.translation[2] - $expectedZ) -gt $tolerance) { throw "Unexpected station edit at observation $index in $dir" }
            }

            $savedLayout = Get-Content -LiteralPath $layoutCopy -Raw | ConvertFrom-Json
            $savedPoint = $savedLayout.boundary[0]
            if ($attachments) {
                $savedPoint = $savedLayout.scene_actors | Where-Object id -eq $point.id
                $stock = @($layout.scene_actors | Where-Object attached_to -eq $support.id)
                if ($stock.Count -ne 114) { throw 'Unexpected number of products on the market island' }
                $byId = @{}
                foreach ($row in $savedLayout.scene_actors) { $byId[$row.id] = $row }
                if ($byId.Count -ne $layout.scene_actors.Count) { throw 'Missing actors after the island edit' }
                foreach ($item in $layout.scene_actors) {
                    $savedItem = $byId[$item.id]
                    $delta = if ($item.attached_to -eq $support.id -or $item.id -eq $support.id) { 0.025 } else { 0 }
                    if (!$savedItem -or $savedItem.attached_to -ne $item.attached_to -or
                        [Math]::Abs($savedItem.position[0] - $item.position[0] - $delta) -gt $tolerance -or
                        [Math]::Abs($savedItem.position[1] - $item.position[1]) -gt $tolerance -or
                        [Math]::Abs($savedItem.position[2] - $item.position[2]) -gt $tolerance) {
                        throw "Unexpected attachment or position for $($item.id)"
                    }
                }
            }
            if ([Math]::Abs($savedPoint.position[0] - $afterX) -gt $tolerance -or (Get-FileHash -LiteralPath $layoutPath).Hash -ne $layoutHash) {
                throw "Station edit did not persist to the disposable layout copy: $layoutCopy"
            }
            $reopenScript = Join-Path $dir 'reopen.json'
            @{schema='phlosion-scene-transform-script-v1'; steps=@(@{frame=0; op='inspect'; object=$point.id})} |
                ConvertTo-Json -Depth 6 | Set-Content -Encoding UTF8 -LiteralPath $reopenScript
            $reopened = Invoke-StationSceneCapture $editor ($arguments + @('--frames=4', "--scene-transform-script=$reopenScript")) (Join-Path $dir 'reopened') 2
            $reopenedPoint = @($reopened.capture.scene_transform_inspections)[0]
            if ($reopenedPoint.id -ne $point.id -or [Math]::Abs($reopenedPoint.translation[0] - $afterX) -gt $tolerance) {
                throw "Station scene did not reopen with the saved position: $dir/reopened/metrics.json"
            }
            Write-Output "PASS ${api}: preview, cancel, save, undo, redo and reopen copied station layout"
        }
    } finally {Pop-Location;foreach($key in $saved.Keys) {[Environment]::SetEnvironmentVariable($key,$saved[$key],'Process')}}
}
$common=@{OutskirtStation=$true;OnlyPreset='noon';OnlyAspect='16x9';RainStyle='hybrid-experiment';CameraPitch=.18;LegacyEditor=$LegacyEditor}
$common.VfxLibraryRoot=$paths.VfxLibraryRoot
if($Stage -in @('all','views')) {
    & "$PSScriptRoot/Verify-SkyWeather.ps1" @common -OutputRoot "$output/field"
    & "$PSScriptRoot/Verify-SkyWeather.ps1" @common -Battle -OutputRoot "$output/battle"
}
if($Stage -in @('all','movement')) {
    $previousUiRoot=[Environment]::GetEnvironmentVariable('PHLOSION_FIELD_UI_ROOT','Process')
    $env:PHLOSION_FIELD_UI_ROOT=$paths.FieldUiRoot
    try {
    # Cross the south edge, then skirt the south face of the relocated stand to reach the east edge.
    $exitReplay=@{schema='phlosion-sdl-replay-v1';events=@(
        @{frame=2;type='key';key='S';down=$true},
        @{frame=2;type='key';key='Left Shift';down=$true},
        @{frame=276;type='key';key='S';down=$false},
        @{frame=276;type='key';key='Left Shift';down=$false})}
    $exitReplay | ConvertTo-Json -Depth 6 | Set-Content -Encoding utf8 "$output/exit-replay.json"
    & "$PSScriptRoot/Verify-SkyWeather.ps1" @common -ReplayPath "$output/exit-replay.json" -CaptureFrame 295 -OutputRoot "$output/exit"
    $eastReplay=@{schema='phlosion-sdl-replay-v1';events=@(
        @{frame=2;type='key';key='S';down=$true},
        @{frame=2;type='key';key='Left Shift';down=$true},
        @{frame=164;type='key';key='S';down=$false},
        @{frame=165;type='key';key='D';down=$true},
        @{frame=500;type='key';key='D';down=$false},
        @{frame=500;type='key';key='Left Shift';down=$false})}
    $eastReplay | ConvertTo-Json -Depth 6 | Set-Content -Encoding utf8 "$output/east-replay.json"
    & "$PSScriptRoot/Verify-SkyWeather.ps1" @common -ReplayPath "$output/east-replay.json" -CaptureFrame 520 -OutputRoot "$output/east"
    } finally {[Environment]::SetEnvironmentVariable('PHLOSION_FIELD_UI_ROOT',$previousUiRoot,'Process')}
}
