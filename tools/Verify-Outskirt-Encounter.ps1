[CmdletBinding()]
param(
    [ValidateSet('opengl', 'vulkan', 'd3d12')][string]$OnlyRenderer = '',
    [ValidateSet('16x9', '21x9')][string]$OnlyAspect = '',
    [ValidateSet('too-far', 'near', 'battle', 'impact', 'returned', 'cancelled', 'gamepad', 'skipped', 'command', 'command-idle', 'second-command', 'move', 'move-second', 'move-orbit-start', 'move-orbit-middle', 'move-orbit-far', 'move-orbit-return', 'move-idle-dolly', 'move-idle-hold', 'move-idle-hold-zoom', 'move-idle-orbit', 'move-idle-willie', 'target', 'target-second', 'resolving', 'bite-attack', 'bite-damage', 'opponent-bite', 'next-turn', 'result', 'battle-returned', 'm2-idle', 'm2-walk', 'm2-run', 'm2-walk-step-before', 'm2-walk-step-up', 'm2-step-before', 'm2-step-up', 'm2-ramp', 'm2-wall', 'm2-npc-block', 'm2-reset', 'm2-focus-lost', 'm2-resume', 'm2-hotplug', 'm2-mouse-camera', 'm2-gamepad-camera', 'm2-analog-slow', 'm2-analog-walk', 'm2-analog-blend', 'm2-analog-run')][string]$OnlyPhase = '',
    [switch]$Controls,
    [switch]$BattleRules,
    [switch]$Gamepad,
    [switch]$M2Scene,
    [ValidateSet('compact', 'expanded')][string]$StatusViewport = '',
    [switch]$RuntimeOnly,
    [switch]$EditorOnly,
    [switch]$SkipReport,
    [switch]$NoFastForward
)
$ErrorActionPreference = 'Stop'
if ($Gamepad -and -not $BattleRules) { throw '-Gamepad requires -BattleRules' }
if ($M2Scene -and ($Controls -or $BattleRules -or $Gamepad)) {
    throw '-M2Scene cannot be combined with battle or controls replay modes'
}
if ($OnlyPhase -like 'm2-*' -and -not $M2Scene) { throw 'M2 phases require -M2Scene' }
if ($M2Scene -and $OnlyPhase -and $OnlyPhase -notlike 'm2-*') {
    throw '-M2Scene requires an M2 phase'
}
if ($StatusViewport -and (-not $BattleRules -or $OnlyPhase -ne 'command' -or $OnlyAspect)) {
    throw '-StatusViewport requires -BattleRules -OnlyPhase command without -OnlyAspect'
}
if ($RuntimeOnly -and -not $BattleRules) { throw '-RuntimeOnly requires -BattleRules' }
if ($EditorOnly -and -not $BattleRules) { throw '-EditorOnly requires -BattleRules' }
if ($EditorOnly -and $RuntimeOnly) { throw 'Choose one capture host' }
$projectRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$engineRoot = (Resolve-Path -LiteralPath (Join-Path $projectRoot '../../Phlosion/PhlosionEngine')).Path
$engineBin = Join-Path $engineRoot 'build-presentation/Debug'
$gameBin = Join-Path $projectRoot 'build/Debug'
$depot = 'D:/ProjectData/Research/PokemonColosseum'
$output = Join-Path $projectRoot $(if ($StatusViewport) { "artifacts/outskirt-battle-rules-$StatusViewport" } elseif ($M2Scene) { 'artifacts/outskirt-m2-scene' } elseif ($Gamepad) { 'artifacts/outskirt-battle-rules-gamepad' } elseif ($BattleRules) { 'artifacts/outskirt-battle-rules' } else { 'artifacts/outskirt-encounter' })
$inputs = @{
    PHLOSION_OUTSKIRT_ENVIRONMENT_GLB = "$depot/OutskirtStand/output/outskirt_outdoor_engine.glb"
    PHLOSION_OUTSKIRT_BATTLE_GLB = "$depot/OutskirtStand/output/outskirt_battle_engine.glb"
    PHLOSION_OUTSKIRT_WES_GLB = "$depot/Wes/jacket/output/wes_field_controller_loops.glb"
    PHLOSION_OUTSKIRT_ENCOUNTER_JSON = "$projectRoot/config/scenes/outskirt_overworld_preview.json"
    PHLOSION_BATTLE_SCENE_JSON = "$projectRoot/config/scenes/outskirt_battle_preview.json"
    PHLOSION_BATTLE_CAST_ROOT = 'D:/ProjectData/Games/PokemonCyberpunk/BattlePreview'
    PHLOSION_BATTLE_POKEMON_ROOT = $projectRoot
    PHLOSION_BATTLE_POKEMON_PLUGIN = "$projectRoot/.phlosion/editor/Debug/PokemonModelPreviewPlugin.dll"
    PHLOSION_BATTLE_WORLD_MATERIAL_PROFILE = 'config/render/world_materials.json'
    PHLOSION_BATTLE_HUD_PNG = "$depot/BattleHud/previews/fight_common-menu_048.png"
    PHLOSION_BATTLE_PORTRAIT_FRAME_PNG = "$depot/BattleHud/vanilla/menu001_upright.png"
    PHLOSION_BATTLE_STATUS_DETAILS_PNG = "$depot/BattleHud/vanilla/menu003_upright.png"
    PHLOSION_BATTLE_PORTRAIT_DIR = "$depot/BattleHud/colosseum_faces"
    PHLOSION_BATTLE_FONT_PNG = "$depot/BattleHud/status_reference_font/status_reference_ascii.png"
    PHLOSION_BATTLE_COMMAND_FRAME_PNG = "$depot/BattleHud/vanilla/menu_009_upright.png"
    PHLOSION_BATTLE_COMMAND_FONT_PNG = "$depot/BattleHud/retail_fonts/font1/font1_ascii.png"
    PHLOSION_BATTLE_MOVE_FONT_PNG = "$depot/BattleHud/retail_fonts/font3/font3_ascii.png"
    PHLOSION_BATTLE_MESSAGE_FONT_PNG = "$depot/BattleHud/retail_fonts/font0/font0_ascii.png"
    PHLOSION_BATTLE_MOVE_TYPE_PNG = "$depot/BattleHud/vanilla/menu005_upright.png"
    PHLOSION_BATTLE_VFX_PLUGIN = "$projectRoot/build/Debug/CyberpunkBattleVfx.dll"
    PHLOSION_VFX_LIBRARY_ROOT = "$projectRoot/../../Phlosion/VFXLibrary"
    PHLOSION_EXPLORATION_CASE = 'outskirt-encounter'
    PHLOSION_EXPLORATION_AUTOMATION = '1'
    PHLOSION_BATTLE_AUDIO_OUTPUT = '0'
    SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS = '1'
}
if ($BattleRules) {
    $inputs.PHLOSION_BATTLE_RULES_PLUGIN = "$projectRoot/build/Debug/CyberpunkBattleRules.dll"
    $inputs.PHLOSION_BATTLE_RULES_JSON = "$projectRoot/config/scenes/outskirt_willie_battle_rules.json"
}
$inputs.PHLOSION_OUTSKIRT_ENCOUNTER_JSON = $inputs.PHLOSION_OUTSKIRT_ENCOUNTER_JSON.Replace('\', '/')
$inputs.PHLOSION_BATTLE_SCENE_JSON = $inputs.PHLOSION_BATTLE_SCENE_JSON.Replace('\', '/')
$inputs.PHLOSION_BATTLE_POKEMON_ROOT = $inputs.PHLOSION_BATTLE_POKEMON_ROOT.Replace('\', '/')
$inputs.PHLOSION_BATTLE_POKEMON_PLUGIN = $inputs.PHLOSION_BATTLE_POKEMON_PLUGIN.Replace('\', '/')
$inputs.PHLOSION_BATTLE_VFX_PLUGIN = $inputs.PHLOSION_BATTLE_VFX_PLUGIN.Replace('\', '/')
$inputs.PHLOSION_VFX_LIBRARY_ROOT = ([IO.Path]::GetFullPath($inputs.PHLOSION_VFX_LIBRARY_ROOT)).Replace('\', '/')
$needed = @(
    "$gameBin/CyberpunkPreviewRuntime.exe", "$engineBin/PhlosionEditor.exe",
    "$gameBin/CyberpunkEditorPlugin.dll",
    "$projectRoot/.phlosion/editor/Debug/CyberpunkEditorPlugin.dll",
    "$projectRoot/phlosion.project.json", "$projectRoot/tests/outskirt_encounter_replay.json",
    "$projectRoot/config/render/world_materials.json"
)
$needed += @($inputs.Values | Where-Object {
    $_ -match '^[A-Za-z]:[/\\]' -and $_ -match '\.(glb|json|png|dll)$'
})
if ($BattleRules) {
    $needed += @('attack', 'damage' | ForEach-Object {
        "$($inputs.PHLOSION_VFX_LIBRARY_ROOT)/effects/colosseum/bite/$_.vfx.json"
    })
    $needed += @('umbreon', 'espeon', 'zigzagoon', 'poochyena' | ForEach-Object {
        "$depot/BattleHud/colosseum_faces/$_.png"
    })
}
if ($Controls) { $needed += "$projectRoot/tests/outskirt_encounter_controls_replay.json" }
if ($BattleRules) { $needed += "$projectRoot/tests/outskirt_battle_rules_replay.json"; $needed += "$projectRoot/tests/outskirt_battle_rules_move_cursor_replay.json"; $needed += "$projectRoot/tests/outskirt_battle_command_camera_replay.json"; $needed += "$projectRoot/tests/outskirt_battle_move_camera_replay.json" }
if ($Gamepad) { $needed += "$projectRoot/tests/outskirt_battle_rules_gamepad_replay.json" }
if ($M2Scene) { $needed += @('walk', 'ramp', 'wall', 'npc_block', 'device', 'mouse_camera', 'gamepad_camera', 'analog_slow', 'analog_walk', 'analog_blend', 'analog_run' | ForEach-Object {
    "$projectRoot/tests/outskirt_m2_${_}_replay.json"
}) }
foreach ($path in $needed) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing encounter input: $path" }
}
$builtEditorPlugin = "$gameBin/CyberpunkEditorPlugin.dll"
$stagedEditorPlugin = "$projectRoot/.phlosion/editor/Debug/CyberpunkEditorPlugin.dll"
if ((Get-FileHash -LiteralPath $builtEditorPlugin).Hash -ne
    (Get-FileHash -LiteralPath $stagedEditorPlugin).Hash) {
    throw 'Staged exploration editor plugin is stale; run tools/Launch-Editor.ps1 before verifying'
}
$previous = @{}
$names = @($inputs.Keys) + @('PHLOSION_EXPLORATION_API', 'PHLOSION_EXPLORATION_HANDSHAKE',
    'PHLOSION_BACKEND_SCREENSHOT_PATH', 'PHLOSION_BACKEND_SCREENSHOT_FRAME',
    'PHLOSION_BATTLE_CAPTURE_FAST_FORWARD_UNTIL')
foreach ($name in $names) { $previous[$name] = [Environment]::GetEnvironmentVariable($name, 'Process') }
try {
    foreach ($name in $inputs.Keys) { [Environment]::SetEnvironmentVariable($name, $inputs[$name], 'Process') }
    New-Item -ItemType Directory -Path $output -Force | Out-Null
    $aspects = if ($StatusViewport) { @('16x9') } elseif ($OnlyAspect) { @($OnlyAspect) } else { @('16x9', '21x9') }
    $apis = if ($OnlyRenderer) { @($OnlyRenderer) } else { @('opengl', 'vulkan', 'd3d12') }
    $hosts = if ($EditorOnly) { @('editor') } elseif ($StatusViewport -or $RuntimeOnly) { @('runtime') } else { @('runtime', 'editor') }
    $phases = if ($OnlyPhase) { @($OnlyPhase) } elseif ($M2Scene) {
        @('m2-idle', 'm2-walk', 'm2-walk-step-before', 'm2-walk-step-up',
            'm2-run', 'm2-step-before', 'm2-step-up',
            'm2-ramp', 'm2-wall', 'm2-npc-block', 'm2-reset', 'm2-focus-lost', 'm2-resume',
            'm2-hotplug', 'm2-mouse-camera', 'm2-gamepad-camera',
            'm2-analog-slow', 'm2-analog-walk', 'm2-analog-blend', 'm2-analog-run')
    } elseif ($Gamepad) {
        @('next-turn')
    } elseif ($BattleRules) {
        @('command', 'move', 'move-second', 'target', 'target-second',
            'resolving', 'bite-attack', 'bite-damage', 'next-turn')
    } elseif ($Controls) {
        @('cancelled', 'gamepad', 'skipped')
    } else { @('too-far', 'near', 'battle', 'impact', 'returned') }
    $frameByPhase = @{ 'too-far' = 8; near = 44; battle = 50; impact = 140; returned = 201;
        cancelled = 75; gamepad = 85; skipped = 95;
        command = 52; 'command-idle' = 280; 'second-command' = 63; move = 57; 'move-second' = 60;
        'move-orbit-start' = 58; 'move-orbit-middle' = 150; 'move-orbit-far' = 300; 'move-orbit-return' = 440;
        'move-idle-dolly' = 1100; 'move-idle-hold' = 1460;
        'move-idle-hold-zoom' = 1510; 'move-idle-orbit' = 620;
        'move-idle-willie' = 1860;
        target = 72; 'target-second' = 75; resolving = 100;
        'bite-attack' = 125; 'bite-damage' = 165; 'opponent-bite' = 270; 'next-turn' = 405;
        result = 598; 'battle-returned' = 605;
        'm2-idle' = 5; 'm2-walk' = 45; 'm2-run' = 25;
        'm2-walk-step-before' = 70; 'm2-walk-step-up' = 75;
        'm2-step-before' = 36; 'm2-step-up' = 38;
        'm2-ramp' = 70; 'm2-wall' = 105; 'm2-npc-block' = 100; 'm2-reset' = 130;
        'm2-focus-lost' = 25; 'm2-resume' = 45; 'm2-hotplug' = 70;
        'm2-mouse-camera' = 20; 'm2-gamepad-camera' = 25;
        'm2-analog-slow' = 25; 'm2-analog-walk' = 25;
        'm2-analog-blend' = 25; 'm2-analog-run' = 25 }
    $replay = if ($Gamepad) { 'outskirt_battle_rules_gamepad_replay.json' } elseif ($BattleRules) { 'outskirt_battle_rules_replay.json' } elseif ($Controls) { 'outskirt_encounter_controls_replay.json' } else { 'outskirt_encounter_replay.json' }
    Push-Location $engineRoot
    try {
        foreach ($aspect in $aspects) {
            $width = if ($StatusViewport -eq 'compact') { 512 } elseif ($StatusViewport -eq 'expanded') { 1280 } elseif ($aspect -eq '21x9') { 840 } else { 832 }
            $height = if ($StatusViewport -eq 'compact') { 288 } elseif ($StatusViewport -eq 'expanded') { 720 } elseif ($aspect -eq '21x9') { 360 } else { 468 }
            foreach ($phase in $phases) {
                $phaseReplay = if ($phase -eq 'command-idle') {
                    'outskirt_battle_command_camera_replay.json'
                } elseif ($phase -like 'move-orbit-*' -or $phase -like 'move-idle-*') {
                    'outskirt_battle_move_camera_replay.json'
                } elseif ($phase -eq 'move-second') {
                    'outskirt_battle_rules_move_cursor_replay.json'
                } elseif ($M2Scene) {
                    if ($phase -in @('m2-idle', 'm2-walk', 'm2-walk-step-before', 'm2-walk-step-up')) { 'outskirt_m2_walk_replay.json' }
                    elseif ($phase -in @('m2-run', 'm2-ramp', 'm2-step-before', 'm2-step-up')) { 'outskirt_m2_ramp_replay.json' }
                    elseif ($phase -in @('m2-focus-lost', 'm2-resume', 'm2-hotplug')) { 'outskirt_m2_device_replay.json' }
                    elseif ($phase -eq 'm2-mouse-camera') { 'outskirt_m2_mouse_camera_replay.json' }
                    elseif ($phase -eq 'm2-gamepad-camera') { 'outskirt_m2_gamepad_camera_replay.json' }
                    elseif ($phase -eq 'm2-npc-block') { 'outskirt_m2_npc_block_replay.json' }
                    elseif ($phase -like 'm2-analog-*') { "outskirt_$($phase.Replace('-', '_'))_replay.json" }
                    else { 'outskirt_m2_wall_replay.json' }
                } else { $replay }
                foreach ($api in $apis) {
                    foreach ($hostName in $hosts) {
                        $frame = $frameByPhase[$phase] + [int]($hostName -eq 'editor')
                        $label = "$aspect-$phase-$api-$hostName"
                        $png = Join-Path $output "$label.png"
                        $handshake = Join-Path $output "$label.json"
                        $log = Join-Path $output "$label.log"
                        [Environment]::SetEnvironmentVariable('PHLOSION_EXPLORATION_API', $api, 'Process')
                        [Environment]::SetEnvironmentVariable('PHLOSION_EXPLORATION_HANDSHAKE', $handshake.Replace('\', '/'), 'Process')
                        [Environment]::SetEnvironmentVariable('PHLOSION_BACKEND_SCREENSHOT_PATH', $png.Replace('\', '/'), 'Process')
                        [Environment]::SetEnvironmentVariable('PHLOSION_BACKEND_SCREENSHOT_FRAME', "$frame", 'Process')
                        $fastForward = if (-not $NoFastForward -and $BattleRules -and ($phase -eq 'command-idle' -or
                            $phase -like 'move-orbit-*' -or $phase -like 'move-idle-*')) {
                            [Math]::Max(0, $frame - 65)
                        } else { 0 }
                        [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_CAPTURE_FAST_FORWARD_UNTIL',
                            "$fastForward", 'Process')
                        $started = [DateTime]::UtcNow
                        $ErrorActionPreference = 'Continue'
                        try {
                            if ($hostName -eq 'runtime') {
                                & "$gameBin/CyberpunkPreviewRuntime.exe" "--api=$api" '--case=outskirt-encounter' '--hidden' `
                                    "--frames=$($frame+1)" "--width=$width" "--height=$height" `
                                    "--input-replay=$projectRoot/tests/$phaseReplay" "--handshake=$handshake" *> $log
                            } else {
                                & "$engineBin/PhlosionEditor.exe" "--project=$projectRoot/phlosion.project.json" "--renderer=$api" '--hidden' `
                                    "--state-directory=$output/editor-state-$api-$aspect" '--fixed-delta=0.016666667' `
                                    "--frames=$($frame+1)" '--game-preview=exploration' '--play-game-preview' `
                                    "--game-aspect=$($aspect.Replace('x', ':'))" `
                                    "--input-replay=$projectRoot/tests/$phaseReplay" *> $log
                            }
                            $nativeExitCode = $LASTEXITCODE
                        } finally { $ErrorActionPreference = 'Stop' }
                        if ($nativeExitCode -ne 0) { throw "$label exited $nativeExitCode; see $log" }
                        foreach ($path in @($png, $handshake)) {
                            if (-not (Test-Path -LiteralPath $path -PathType Leaf) -or
                                (Get-Item -LiteralPath $path).LastWriteTimeUtc -lt $started) {
                                throw "Missing or stale $label output: $path"
                            }
                        }
                        Write-Host "PASS $label"
                    }
                }
            }
        }
    } finally { Pop-Location }
} finally {
    foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name, $previous[$name], 'Process') }
}
if ($StatusViewport -and -not ($SkipReport -or $OnlyRenderer)) {
    & py -3.13 (Join-Path $PSScriptRoot 'verify_outskirt_battle_rules.py') $output '--status-viewport' $StatusViewport
    if ($LASTEXITCODE -ne 0) { throw 'Resized battle status verification failed' }
} elseif ($M2Scene -and -not ($SkipReport -or $OnlyRenderer -or $OnlyAspect)) {
    if ($OnlyPhase) {
        & py -3.13 (Join-Path $PSScriptRoot 'verify_outskirt_m2_scene.py') $output $OnlyPhase
    } else {
        & py -3.13 (Join-Path $PSScriptRoot 'verify_outskirt_m2_scene.py') $output
    }
    if ($LASTEXITCODE -ne 0) { throw 'Outskirt M2 scene verification failed' }
} elseif ($Gamepad) {
    foreach ($aspect in $aspects) {
        foreach ($api in $apis) {
            foreach ($hostName in @('runtime', 'editor')) {
                $phase = if ($OnlyPhase) { $OnlyPhase } else { 'next-turn' }
                $state = Get-Content -LiteralPath (Join-Path $output "$aspect-$phase-$api-$hostName.json") -Raw | ConvertFrom-Json
                $rules = $state.battle.rules
                $valid = if ($phase -eq 'command') {
                    $rules.turn -eq 1 -and $rules.screen -eq 'command' -and $rules.cursor -eq 2
                } else {
                    $rules.turn -eq 2 -and $rules.screen -eq 'command' -and
                    @($rules.history).Count -eq 4 -and
                    $rules.history[0] -like 'Espeon USED Swift ON Poochyena*' -and
                    $rules.party[3].hp -eq 19
                }
                if ($state.mode -ne 'battle' -or -not $valid) {
                    throw "Gamepad battle input failed: $aspect $api $hostName"
                }
            }
        }
    }
    Write-Host $(if ($OnlyPhase -eq 'command') {
        'PASS left-stick command selection'
    } else {
        'PASS gamepad command, move, target, and turn resolution'
    })
} elseif ($BattleRules -and -not ($SkipReport -or $StatusViewport -or $RuntimeOnly -or $EditorOnly -or $OnlyRenderer -or $OnlyAspect) -and
          $OnlyPhase -notin @('result', 'battle-returned')) {
    $reportArgs = @($output)
    if ($OnlyPhase) { $reportArgs += @('--phases', $OnlyPhase) }
    & py -3.13 (Join-Path $PSScriptRoot 'verify_outskirt_battle_rules.py') @reportArgs
    if ($LASTEXITCODE -ne 0) { throw 'Interactive battle parity verification failed' }
} elseif ($Controls) {
    foreach ($aspect in $aspects) {
        foreach ($api in $apis) {
            foreach ($hostName in @('runtime', 'editor')) {
                foreach ($phase in $phases) {
                    $state = Get-Content -LiteralPath (Join-Path $output "$aspect-$phase-$api-$hostName.json") -Raw | ConvertFrom-Json
                    $expectedMode = if ($phase -eq 'gamepad') { 'battle' } else { 'overworld' }
                    $expectedCount = if ($phase -eq 'cancelled') { 1 } else { 2 }
                    $expectedOutcome = if ($phase -eq 'cancelled') { 'cancelled' } elseif ($phase -eq 'skipped') { 'skipped' } else { 'cancelled' }
                    if ($state.mode -ne $expectedMode -or $state.encounter_count -ne $expectedCount -or
                        $state.last_outcome -ne $expectedOutcome) {
                        throw "Unexpected encounter control transition: $aspect-$phase-$api-$hostName"
                    }
                }
            }
        }
    }
    Write-Host 'PASS cancel, gamepad re-engage, and skip return transitions'
} elseif (-not $SkipReport -and -not ($OnlyRenderer -or $OnlyAspect -or $OnlyPhase)) {
    & py -3.13 (Join-Path $PSScriptRoot 'verify_outskirt_encounter.py') $output
    if ($LASTEXITCODE -ne 0) { throw 'Outskirt encounter parity verification failed' }
}
