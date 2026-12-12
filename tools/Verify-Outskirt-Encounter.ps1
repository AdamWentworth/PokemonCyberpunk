[CmdletBinding()]
param(
    [ValidateSet('Debug', 'RelWithDebInfo', 'Release')][string]$Configuration = 'Debug',
    [ValidateSet('vulkan', 'd3d12')][string]$OnlyRenderer = '',
    [ValidateSet('16x9', '21x9')][string]$OnlyAspect = '',
    [ValidateSet('too-far', 'near', 'battle', 'impact', 'returned', 'cancelled', 'gamepad', 'skipped', 'command', 'command-idle', 'second-command', 'move', 'move-second', 'move-orbit-start', 'move-orbit-middle', 'move-orbit-far', 'move-orbit-return', 'move-idle-dolly', 'move-idle-wes-start', 'move-idle-wes-zoom', 'move-idle-orbit', 'move-idle-return', 'target', 'target-second', 'resolving', 'bite-attack', 'bite-damage-start', 'bite-damage-onset', 'bite-damage', 'bite-lethal', 'bite-faint', 'bite-recall', 'bite-recall-hidden', 'opponent-bite', 'opponent-bite-attack', 'opponent-bite-damage', 'next-turn', 'result', 'battle-returned', 'bite-pace-windup', 'bite-pace-overlap', 'bite-pace-attack', 'bite-pace-damage-start', 'bite-pace-damage-onset', 'bite-pace-impact', 'bite-pace-damage-tail', 'bite-pace-recovery', 'confusion-lead', 'confusion-attack', 'confusion-preimpact', 'confusion-hit-onset', 'confusion-damage', 'confusion-launch', 'confusion-recoil', 'confusion-recovery', 'confusion-return', 'confusion-reaction-last', 'confusion-reaction-end', 'confusion-handoff', 'm2-idle', 'm2-walk', 'm2-run', 'm2-walk-step-before', 'm2-walk-step-up', 'm2-step-before', 'm2-step-up', 'm2-ramp', 'm2-wall', 'm2-npc-block', 'm2-reset', 'm2-focus-lost', 'm2-resume', 'm2-hotplug', 'm2-mouse-camera', 'm2-gamepad-camera', 'm2-analog-slow', 'm2-analog-walk', 'm2-analog-blend', 'm2-analog-run')][string]$OnlyPhase = '',
    [switch]$Controls,
    [switch]$BattleRules,
    [switch]$BattleCompletion,
    [switch]$Arrival,
    [switch]$Confusion,
    [switch]$PacedBattle,
    [switch]$BattleStartup,
    [switch]$StartupClockOnly,
    [switch]$Gamepad,
    [switch]$M2Scene,
    [ValidateSet('compact', 'expanded')][string]$StatusViewport = '',
    [switch]$RuntimeOnly,
    [switch]$EditorOnly,
    [switch]$LegacyEditor,
    [switch]$SkipReport,
    [ValidateRange(2,65)][int]$CaptureWarmupTicks = 8,
    [switch]$NoFastForward,
    [switch]$AudioOutput,
    [string]$RulesOverride = '',
    [string]$ReplayOverride = '',
    [string]$SceneOverride = '',
    [int]$FrameOverride = 0,
    [string]$OutputOverride = '',
    [string]$OutputRoot = '',
    [string]$BuildDirectory,
    [string]$DepotRoot,
    [string]$BattleCastRoot,
    [string]$VfxLibraryRoot
)
$ErrorActionPreference = 'Stop'
if ($BattleCompletion) {
    if ($BattleStartup -or $Controls -or $PacedBattle -or $Confusion -or $Gamepad -or $M2Scene -or
        $StatusViewport -or $Arrival -or $LegacyEditor -or ($OnlyPhase -and $OnlyPhase -notin @('result', 'battle-returned'))) {
        throw '-BattleCompletion uses the Qt keyboard replay for result and battle-returned'
    }
    if (-not $SkipReport -and ($OnlyPhase -or $OnlyAspect -or $OnlyRenderer -or $EditorOnly -or $RuntimeOnly)) {
        throw 'The completion report requires both phases, aspects, renderers, and hosts. Use -SkipReport for a partial capture.'
    }
    $BattleRules = $true
}
if ($StartupClockOnly -and -not $BattleStartup) {throw '-StartupClockOnly requires -BattleStartup'}
if ($Arrival -and (-not $BattleRules -or -not $FrameOverride -or -not $SkipReport)) {
    throw 'Use Verify-Battle-Arrival.ps1 for opening captures, or provide custom frame/rules/replay/output and SkipReport.'
}
if ($BattleStartup -and (-not $BattleRules -or $PacedBattle -or $Confusion -or $Controls -or
    $Gamepad -or $M2Scene -or $StatusViewport -or $RuntimeOnly -or $OnlyPhase -or $AudioOutput -or
    $RulesOverride -or $ReplayOverride -or $SceneOverride -or $FrameOverride -or $OutputOverride)) {
    throw '-BattleStartup requires -BattleRules and uses its own real-time editor phases'
}
if (($RulesOverride -or $ReplayOverride -or $SceneOverride -or $FrameOverride -or $OutputOverride) -and
    (-not $BattleRules -or -not $SkipReport -or $OnlyPhase -ne 'resolving' -or
     -not $RulesOverride -or -not $ReplayOverride -or $FrameOverride -lt 80 -or -not $OutputOverride)) {
    throw 'Custom captures require BattleRules, SkipReport, phase resolving and all four overrides; the caller owns their content oracle.'
}
if ($Gamepad -and -not $BattleRules) { throw '-Gamepad requires -BattleRules' }
if ($Confusion -and (-not $BattleRules -or $PacedBattle -or $M2Scene -or $Gamepad -or
    ($OnlyPhase -and $OnlyPhase -notlike 'confusion-*'))) {
    throw '-Confusion requires -BattleRules and a Confusion phase or no phase'
}
if ($PacedBattle -and (-not $BattleRules -or ($OnlyPhase -and $OnlyPhase -notlike 'bite-pace-*') -or $Controls -or $Gamepad -or
        $M2Scene -or $StatusViewport -or $RuntimeOnly -or $EditorOnly)) {
    throw '-PacedBattle requires -BattleRules and a Bite pacing phase or no phase'
}
if ($M2Scene -and ($Controls -or $BattleRules -or $Gamepad)) {
    throw '-M2Scene cannot be combined with battle or controls replay modes'
}
if ($OnlyPhase -like 'm2-*' -and -not $M2Scene) { throw 'M2 phases require -M2Scene' }
if ($OnlyPhase -like 'confusion-*' -and -not $Confusion) { throw 'Confusion phases require -Confusion' }
if ($M2Scene -and $OnlyPhase -and $OnlyPhase -notlike 'm2-*') {
    throw '-M2Scene requires an M2 phase'
}
if ($StatusViewport -and (-not $BattleRules -or $OnlyPhase -ne 'command' -or $OnlyAspect)) {
    throw '-StatusViewport requires -BattleRules -OnlyPhase command without -OnlyAspect'
}
if ($AudioOutput -and -not $BattleRules) { throw '-AudioOutput requires -BattleRules' }
$knockoutPhases = @('bite-lethal', 'bite-faint', 'bite-recall', 'bite-recall-hidden')
if ($OnlyPhase -in $knockoutPhases -and -not $BattleRules) { throw 'Lethal Bite phases require -BattleRules' }
if (($RuntimeOnly -or $EditorOnly) -and -not ($BattleRules -or $M2Scene)) {
    throw 'Single-host captures require -BattleRules or -M2Scene'
}
if ($EditorOnly -and $RuntimeOnly) { throw 'Choose one capture host' }
$projectRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$battleRuleCaptures = if ($BattleRules) {
    Get-Content -LiteralPath "$projectRoot/tests/fixtures/outskirt_battle_rule_captures.json" -Raw | ConvertFrom-Json
}
$bitePacing = if ($PacedBattle) {
    Get-Content -LiteralPath "$projectRoot/tests/fixtures/bite_pacing.json" -Raw | ConvertFrom-Json
}
$engineRoot = (Resolve-Path -LiteralPath (Join-Path $projectRoot '../../Phlosion/PhlosionEngine')).Path
$editor = if ($LegacyEditor) {
    Join-Path $engineRoot "build-presentation/$Configuration/PhlosionEditor.exe"
} else {
    Join-Path $engineRoot "build/$Configuration/qt-editor/PhlosionQtEditor.exe"
}
$build = if ($BuildDirectory) { (Resolve-Path -LiteralPath $BuildDirectory).Path } else { Join-Path $projectRoot 'build' }
$gameBin = Join-Path $build $Configuration
. (Join-Path $PSScriptRoot 'CyberpunkContent.ps1')
$rootOptions = @{}
foreach ($key in @('DepotRoot','BattleCastRoot','VfxLibraryRoot')) {
    if ($PSBoundParameters.ContainsKey($key)) { $rootOptions[$key] = $PSBoundParameters[$key] }
}
$paths = Get-CyberpunkContentPaths -ProjectRoot $projectRoot -Configuration $Configuration @rootOptions
if ($BuildDirectory) {
    $paths.GamePlugin = Join-Path $gameBin 'CyberpunkBattleVfx.dll'
    $paths.RulesPlugin = Join-Path $gameBin 'CyberpunkBattleRules.dll'
}
$depot = $paths.DepotRoot
$output = Join-Path $projectRoot $(if ($Confusion) { 'artifacts/outskirt-confusion' } elseif ($PacedBattle) { 'artifacts/outskirt-bite-pacing' } elseif ($OnlyPhase -in $knockoutPhases) { 'artifacts/outskirt-bite-lethal' } elseif ($StatusViewport) { "artifacts/outskirt-battle-rules-$StatusViewport" } elseif ($M2Scene) { 'artifacts/outskirt-m2-scene' } elseif ($Gamepad) { 'artifacts/outskirt-battle-rules-gamepad' } elseif ($BattleRules) { 'artifacts/outskirt-battle-rules' } else { 'artifacts/outskirt-encounter' })
if ($BattleCompletion) { $output = Join-Path $projectRoot 'artifacts/outskirt-battle-completion' }
if ($OutputRoot) { $output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot) }
$inputs = Get-CyberpunkBattleEnvironment -Paths $paths -BattleRules:$BattleRules
$inputs.PHLOSION_EXPLORATION_CASE = 'outskirt-encounter'
$inputs.PHLOSION_EXPLORATION_AUTOMATION = '1'
$inputs.PHLOSION_BATTLE_SKIP_ARRIVAL = if ($Arrival) { '0' } else { '1' }
$inputs.PHLOSION_BATTLE_AUDIO_OUTPUT = '0'
$inputs.PHLOSION_BATTLE_CAPTURE_WITHOUT_OVERLAY = '0'
$inputs.SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS = '1'
$inputs.PHLOSION_FIELD_UI_ROOT = $paths.FieldUiRoot
$inputs.PHLOSION_FIELD_PROFILE_JSON = Join-Path $projectRoot 'config/scenes/outskirt_field_menu.json'
if ($AudioOutput) { $inputs.PHLOSION_BATTLE_AUDIO_OUTPUT = '1' }
if ($SceneOverride) { $inputs.PHLOSION_BATTLE_SCENE_JSON = [IO.Path]::GetFullPath($SceneOverride) }
if ($OutputOverride) { $output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputOverride) }
if ($BattleRules) {
    $inputs.PHLOSION_BATTLE_RULES_JSON = "$projectRoot/tests/fixtures/legacy_battle_rules.json"
    if ($RulesOverride) { $inputs.PHLOSION_BATTLE_RULES_JSON = [IO.Path]::GetFullPath($RulesOverride).Replace('\','/') }
}
if ($OnlyPhase -in $knockoutPhases) {
    New-Item -ItemType Directory -Path $output -Force | Out-Null
    $lethalRules = Get-Content -LiteralPath $paths.RulesConfig -Raw | ConvertFrom-Json
    $lethalRules.pokemon[2].max_hp = 1
    $lethalPath = Join-Path $output 'willie_battle_lethal.json'
    $lethalRules | ConvertTo-Json -Depth 20 | Set-Content -LiteralPath $lethalPath
    $inputs.PHLOSION_BATTLE_RULES_JSON = $lethalPath.Replace('\', '/')
}
if ($PacedBattle -or $BattleStartup) { $inputs.PHLOSION_EXPLORATION_CASE = 'outskirt-battle' }
if ($BattleStartup) {
    if (-not $OutputRoot) {$output = Join-Path $projectRoot 'artifacts/battle-startup'}
    $inputs.PHLOSION_BATTLE_STARTUP_TRACE = '1'
}
# The scripted reference uses fixed lighting and exact frame comparisons.
# Match both field clocks before entering battle and after returning.
$scriptedReference = !$BattleRules -and !$Controls -and !$M2Scene
$alignFieldStartup = ($M2Scene -or $scriptedReference) -and !$LegacyEditor
$alignBattleStartup = $BattleRules -and
    -not ($LegacyEditor -or $BattleStartup -or $PacedBattle -or $BattleCompletion -or
          $Confusion -or $Gamepad -or $Arrival -or $StatusViewport -or $ReplayOverride)
if ($BattleCompletion -or $alignFieldStartup -or ($BattleStartup -and -not $StartupClockOnly)) {
    $inputs.PHLOSION_WORLD_ENVIRONMENT = 'legacy'
    $inputs.PHLOSION_WORLD_WEATHER = 'clear'
}
if ($M2Scene -and $alignFieldStartup) {
    $inputs.PHLOSION_DISABLE_SCREEN_REFLECTIONS = '1'
    $inputs.PHLOSION_DISABLE_LOCAL_REFLECTIONS = '1'
}
$inputs.PHLOSION_OUTSKIRT_ENCOUNTER_JSON = $inputs.PHLOSION_OUTSKIRT_ENCOUNTER_JSON.Replace('\', '/')
$inputs.PHLOSION_BATTLE_SCENE_JSON = $inputs.PHLOSION_BATTLE_SCENE_JSON.Replace('\', '/')
$inputs.PHLOSION_BATTLE_POKEMON_ROOT = $inputs.PHLOSION_BATTLE_POKEMON_ROOT.Replace('\', '/')
$inputs.PHLOSION_BATTLE_POKEMON_PLUGIN = $inputs.PHLOSION_BATTLE_POKEMON_PLUGIN.Replace('\', '/')
$inputs.PHLOSION_BATTLE_VFX_PLUGIN = $inputs.PHLOSION_BATTLE_VFX_PLUGIN.Replace('\', '/')
$inputs.PHLOSION_VFX_LIBRARY_ROOT = ([IO.Path]::GetFullPath($inputs.PHLOSION_VFX_LIBRARY_ROOT)).Replace('\', '/')
$hosts = if ($PacedBattle -or $BattleStartup -or $EditorOnly) { @('editor') } elseif ($StatusViewport -or $RuntimeOnly) { @('runtime') } else { @('runtime', 'editor') }
$needed = @(
    "$gameBin/CyberpunkEditorPlugin.dll",
    "$projectRoot/.phlosion/editor/$Configuration/CyberpunkEditorPlugin.dll",
    "$projectRoot/phlosion.project.json", "$projectRoot/tests/outskirt_encounter_replay.json",
    "$projectRoot/config/render/world_materials.json"
)
if ('editor' -in $hosts) { $needed += $editor }
if ('runtime' -in $hosts) { $needed += "$gameBin/CyberpunkRuntime.exe" }
$needed += @($inputs.Values | Where-Object {
    $_ -match '^[A-Za-z]:[/\\]' -and $_ -match '\.(glb|json|png|dll)$'
})
if ($BattleRules) {
    $needed += @('attack', 'damage' | ForEach-Object {
        "$($inputs.PHLOSION_VFX_LIBRARY_ROOT)/effects/colosseum/bite/$_.vfx.json"
    })
    $needed += @('attack-3d', 'damage' | ForEach-Object {
        "$($inputs.PHLOSION_VFX_LIBRARY_ROOT)/effects/colosseum/confusion/$_.vfx.json"
    })
    $needed += @('umbreon', 'espeon', 'zigzagoon', 'poochyena' | ForEach-Object {
        "$depot/BattleHud/colosseum_faces/$_.png"
    })
}
if ($Confusion) {
    $needed += "$projectRoot/tests/outskirt_confusion_replay.json"
    $needed += "$projectRoot/config/scenes/outskirt_confusion_camera.json"
}
if ($Controls) { $needed += "$projectRoot/tests/outskirt_encounter_controls_replay.json" }
if ($BattleRules) { $needed += "$projectRoot/tests/outskirt_battle_rules_replay.json"; $needed += "$projectRoot/tests/outskirt_battle_rules_move_cursor_replay.json"; $needed += "$projectRoot/tests/outskirt_battle_command_camera_replay.json"; $needed += "$projectRoot/tests/outskirt_battle_move_camera_replay.json" }
if ($PacedBattle) { $needed += "$projectRoot/tests/outskirt_battle_paced_replay.json" }
if ($Gamepad) { $needed += "$projectRoot/tests/outskirt_battle_rules_gamepad_replay.json" }
if ($M2Scene) { $needed += @('walk', 'ramp', 'wall', 'npc_block', 'device', 'mouse_camera', 'gamepad_camera', 'analog_slow', 'analog_walk', 'analog_blend', 'analog_run' | ForEach-Object {
    "$projectRoot/tests/outskirt_m2_${_}_replay.json"
}) }
foreach ($path in $needed) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing encounter input: $path" }
}
$builtEditorPlugin = "$gameBin/CyberpunkEditorPlugin.dll"
$stagedEditorPlugin = "$projectRoot/.phlosion/editor/$Configuration/CyberpunkEditorPlugin.dll"
if ((Get-FileHash -LiteralPath $builtEditorPlugin).Hash -ne
    (Get-FileHash -LiteralPath $stagedEditorPlugin).Hash) {
    if ($BuildDirectory) {
        throw "The staged editor plugin must match the selected build ($builtEditorPlugin)."
    }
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
    $apis = if ($OnlyRenderer) { @($OnlyRenderer) } else { @(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1")) }
    $phases = if ($Confusion) { if ($OnlyPhase) { @($OnlyPhase) } else { @('confusion-lead', 'confusion-attack', 'confusion-preimpact', 'confusion-hit-onset', 'confusion-damage', 'confusion-launch', 'confusion-recoil', 'confusion-recovery') } } elseif ($PacedBattle) { if ($OnlyPhase) { @($OnlyPhase) } else { @($bitePacing.phases.PSObject.Properties.Name) } } elseif ($OnlyPhase) { @($OnlyPhase) } elseif ($M2Scene) {
        @('m2-idle', 'm2-walk', 'm2-walk-step-before', 'm2-walk-step-up',
            'm2-run', 'm2-step-before', 'm2-step-up',
            'm2-ramp', 'm2-wall', 'm2-npc-block', 'm2-reset', 'm2-focus-lost', 'm2-resume',
            'm2-hotplug', 'm2-mouse-camera', 'm2-gamepad-camera',
            'm2-analog-slow', 'm2-analog-walk', 'm2-analog-blend', 'm2-analog-run')
    } elseif ($Gamepad) {
        @('next-turn')
    } elseif ($BattleCompletion) {
        @('result', 'battle-returned')
    } elseif ($BattleRules) {
        @($battleRuleCaptures.default_frames.PSObject.Properties.Name)
    } elseif ($Controls) {
        @('cancelled', 'gamepad', 'skipped')
    } else { @('too-far', 'near', 'battle', 'impact', 'returned') }
    $frameByPhase = @{ 'too-far' = 8; near = 44; battle = 50; impact = 140; returned = 201;
        cancelled = 75; gamepad = 85; skipped = 95;
        'confusion-lead' = 105; 'confusion-attack' = 190; 'confusion-preimpact' = 308;
        'confusion-hit-onset' = 323; 'confusion-damage' = 330; 'confusion-launch' = 334;
        'confusion-recoil' = 350; 'confusion-recovery' = 380;
        'confusion-return' = 575; 'confusion-reaction-last' = 613;
        'confusion-reaction-end' = 614; 'confusion-handoff' = 616;
        result = 3290; 'battle-returned' = 3306;
        'm2-idle' = 5; 'm2-walk' = 45; 'm2-run' = 25;
        'm2-walk-step-before' = 70; 'm2-walk-step-up' = 75;
        'm2-step-before' = 36; 'm2-step-up' = 38;
        'm2-ramp' = 70; 'm2-wall' = 105; 'm2-npc-block' = 100; 'm2-reset' = 130;
        'm2-focus-lost' = 25; 'm2-resume' = 45; 'm2-hotplug' = 70;
        'm2-mouse-camera' = 20; 'm2-gamepad-camera' = 25;
        'm2-analog-slow' = 25; 'm2-analog-walk' = 25;
        'm2-analog-blend' = 25; 'm2-analog-run' = 25 }
    if ($BattleRules) {
        foreach ($frames in @($battleRuleCaptures.default_frames, $battleRuleCaptures.additional_frames, $battleRuleCaptures.knockout_frames)) {
            foreach ($phase in $frames.PSObject.Properties) {
                $frameByPhase[$phase.Name] = $phase.Value
            }
        }
    }
    if ($Gamepad) { $frameByPhase['next-turn'] = $battleRuleCaptures.gamepad_next_turn_frame }
    if ($PacedBattle) {
        $actionStart = if ($LegacyEditor) { $bitePacing.action_start_tick.legacy } else { $bitePacing.action_start_tick.qt }
        foreach ($phase in $bitePacing.phases.PSObject.Properties) {
            $tick = $actionStart + $phase.Value.action_delay
            if ($tick % $bitePacing.ticks_per_frame) { throw "Unaligned paced Bite capture for $($phase.Name)" }
            $frameByPhase[$phase.Name] = [int]($tick / $bitePacing.ticks_per_frame)
        }
    }
    $replay = if ($Confusion) { 'outskirt_confusion_replay.json' } elseif ($PacedBattle) { 'outskirt_battle_paced_replay.json' } elseif ($Gamepad) { 'outskirt_battle_rules_gamepad_replay.json' } elseif ($BattleRules) { 'outskirt_battle_rules_replay.json' } elseif ($Controls) { 'outskirt_encounter_controls_replay.json' } else { 'outskirt_encounter_replay.json' }
    $editorReplayOffset = if ($BattleCompletion -or $alignFieldStartup) { 2 } else { 1 }
    if ($BattleCompletion -and 'runtime' -in $hosts) {
        # Give standalone the two field renders Qt performs while entering Play.
        # Pause before movement so both hosts still run the same simulation ticks.
        $runtimeReplay = Get-Content -LiteralPath "$projectRoot/tests/$replay" -Raw | ConvertFrom-Json
        $runtimeReplay.events = @(
            $runtimeReplay.events | Where-Object frame -lt 8
            @{ frame = 8; type = 'state'; paused = $true }
            @{ frame = 10; type = 'state'; paused = $false }
            foreach ($event in $runtimeReplay.events | Where-Object frame -ge 8) {
                $event.frame += $editorReplayOffset
                $event
            }
        )
        $completionRuntimeReplay = Join-Path $output 'completion-runtime-replay.json'
        $runtimeReplay | ConvertTo-Json -Depth 10 | Set-Content -Encoding UTF8 -LiteralPath $completionRuntimeReplay
    }
    if ($BattleStartup) {
        $phases = @('startup-loaded', 'startup-running', 'startup-restarted', 'startup-transition')
        $frameByPhase['startup-loaded'] = 2
        $frameByPhase['startup-running'] = 12
        $frameByPhase['startup-restarted'] = 16
        $frameByPhase['startup-transition'] = 30
        $startupReplay = Join-Path $output 'empty-replay.json'
        '{"schema":"phlosion-sdl-replay-v1","events":[]}' | Set-Content -LiteralPath $startupReplay
        '{"schema":"phlosion-sdl-replay-v1","events":[{"frame":6,"type":"key","key":"R","down":true},{"frame":7,"type":"key","key":"R","down":false}]}' |
            Set-Content -LiteralPath (Join-Path $output 'restart-replay.json')
        '{"schema":"phlosion-sdl-replay-v1","events":[{"frame":6,"type":"key","key":"E","down":true},{"frame":7,"type":"key","key":"E","down":false}]}' |
            Set-Content -LiteralPath (Join-Path $output 'transition-replay.json')
        $nearWillie = Get-Content -LiteralPath $inputs.PHLOSION_OUTSKIRT_ENCOUNTER_JSON -Raw | ConvertFrom-Json
        $nearWillie.wes_spawn = @(-3.5, .9, 3.0)
        $nearWillie | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath (Join-Path $output 'near-willie.json')
    }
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
                $replayPath = if ($ReplayOverride) { [IO.Path]::GetFullPath($ReplayOverride) } else { "$projectRoot/tests/$phaseReplay" }
                if ($BattleStartup) {
                    $replayPath = $startupReplay
                    $env:PHLOSION_EXPLORATION_CASE = 'outskirt-battle'
                    $env:PHLOSION_OUTSKIRT_ENCOUNTER_JSON = $inputs.PHLOSION_OUTSKIRT_ENCOUNTER_JSON
                    if ($phase -eq 'startup-restarted') { $replayPath = Join-Path $output 'restart-replay.json' }
                    if ($phase -eq 'startup-transition') {
                        $replayPath = Join-Path $output 'transition-replay.json'
                        $env:PHLOSION_EXPLORATION_CASE = 'outskirt-encounter'
                        $env:PHLOSION_OUTSKIRT_ENCOUNTER_JSON = Join-Path $output 'near-willie.json'
                    }
                }
                $editorReplayPath = $replayPath
                $runtimeReplayPath = if ($BattleCompletion) { $completionRuntimeReplay } else { $replayPath }
                if ($alignBattleStartup -and 'runtime' -in $hosts) {
                    # Qt presents the loading frame before the field clock advances.
                    # Keep the original input indices and align the standalone clock.
                    $standaloneReplay = Get-Content -LiteralPath $replayPath -Raw | ConvertFrom-Json
                    if (@($standaloneReplay.events | Where-Object frame -lt 2).Count) {
                        throw "Cannot pause the startup tick in $replayPath because it contains frame-one input."
                    }
                    $standaloneReplay.events = @(
                        @{ frame = 1; type = 'state'; paused = $true }
                        @{ frame = 2; type = 'state'; paused = $false }
                        $standaloneReplay.events
                    )
                    $runtimeReplayPath = Join-Path $output "$phase-standalone-replay.json"
                    $standaloneReplay | ConvertTo-Json -Depth 10 | Set-Content -Encoding UTF8 -LiteralPath $runtimeReplayPath
                }
                if ($alignFieldStartup -and 'runtime' -in $hosts) {
                    # Qt prewarms two connected views and resets its fixed clock after each.
                    # Keep the standalone tick on frame 1 and hold frames 2 and 3.
                    $standaloneReplay = Get-Content -LiteralPath $replayPath -Raw | ConvertFrom-Json
                    $shiftedEvents = @($standaloneReplay.events | ForEach-Object { $_.frame += $editorReplayOffset; $_ })
                    $standaloneReplay.events = @(
                        @{ frame = 2; type = 'state'; paused = $true }
                        $shiftedEvents | Where-Object frame -lt 4
                        @{ frame = 4; type = 'state'; paused = $false }
                        $shiftedEvents | Where-Object frame -ge 4
                    )
                    $runtimeReplayPath = Join-Path $output "$phase-standalone-replay.json"
                    $standaloneReplay | ConvertTo-Json -Depth 10 | Set-Content -Encoding UTF8 -LiteralPath $runtimeReplayPath
                }
                # Arrival's snapshot adds a Game clock reset frame in Qt, so
                # its editor captures use the original replay indices.
                if ('editor' -in $hosts -and !$LegacyEditor -and !$Arrival) {
                    # Qt's one-based replay starts at zero-based render frame 0.
                    # Shift the scripted events to preserve the matrix's render frames.
                    $qtReplay = Get-Content -LiteralPath $replayPath -Raw | ConvertFrom-Json
                    foreach ($event in $qtReplay.events) { $event.frame += $editorReplayOffset }
                    $editorReplayPath = Join-Path $output "$phase-qt-replay.json"
                    $qtReplay | ConvertTo-Json -Depth 10 | Set-Content -Encoding UTF8 -LiteralPath $editorReplayPath
                }
                foreach ($api in $apis) {
                    foreach ($hostName in $hosts) {
                        $frameOffset = if ($BattleCompletion -or $alignFieldStartup) { $editorReplayOffset } else {
                            [int]($hostName -eq 'editor' -and -not ($PacedBattle -or $BattleStartup))
                        }
                        $frame = $frameByPhase[$phase] + $frameOffset
                        if ($FrameOverride) {
                            $frame = $FrameOverride + [int]($hostName -eq 'editor')
                            if ($Arrival -and $LegacyEditor -and $hostName -eq 'editor') { $frame++ }
                        }
                        # Pair resolving frames with their identical scene before the HUD.
                        # This isolates panel opacity from lighting and particles underneath it.
                        $variants = if ($BattleRules -and -not $FrameOverride -and $phase -in @(
                            'resolving', 'bite-attack', 'bite-damage-start', 'bite-damage-onset', 'bite-damage',
                            'opponent-bite', 'opponent-bite-attack', 'opponent-bite-damage')) {
                            @('', '-background')
                        } else { @('') }
                        foreach ($suffix in $variants) {
                            $label = "$aspect-$phase-$api-$hostName$suffix"
                            $env:PHLOSION_BATTLE_CAPTURE_WITHOUT_OVERLAY = if ($suffix) { '1' } else { '0' }
                            $png = Join-Path $output "$label.png"
                            $handshake = Join-Path $output "$label.json"
                            $log = Join-Path $output "$label.log"
                            [Environment]::SetEnvironmentVariable('PHLOSION_EXPLORATION_API', $api, 'Process')
                            [Environment]::SetEnvironmentVariable('PHLOSION_EXPLORATION_HANDSHAKE', $handshake.Replace('\', '/'), 'Process')
                            [Environment]::SetEnvironmentVariable('PHLOSION_BACKEND_SCREENSHOT_PATH', $png.Replace('\', '/'), 'Process')
                            [Environment]::SetEnvironmentVariable('PHLOSION_BACKEND_SCREENSHOT_FRAME', "$frame", 'Process')
                            $fastForward = if (-not $NoFastForward -and $BattleRules -and ($Confusion -or $PacedBattle -or $phase -in @('resolving', 'bite-attack', 'bite-damage-start', 'bite-damage-onset', 'bite-damage', 'bite-lethal', 'bite-faint', 'bite-recall', 'bite-recall-hidden', 'opponent-bite', 'opponent-bite-attack', 'opponent-bite-damage', 'next-turn', 'result', 'battle-returned') -or $phase -eq 'command-idle' -or
                                $phase -like 'move-orbit-*' -or $phase -like 'move-idle-*')) {
                                # Encounter replays enter battle at runtime frame 45;
                                # account for the render offset before advancing battle ticks.
                                $battleOffset = if ($BattleCompletion) { $frameOffset } else { [int]($hostName -eq 'editor') }
                                # Qt renders an extra arrival snapshot before the battle clock runs.
                                # Submit one more standalone warmup view so temporal sampling
                                # reaches the same phase at the requested battle tick.
                                if ($Arrival -and !$LegacyEditor -and $hostName -eq 'runtime') { $battleOffset++ }
                                $battleTick = $frame - 45 - $battleOffset
                                if ($PacedBattle) { [Math]::Max(0, $frame - 65) }
                                else { [Math]::Max(0, $battleTick - $CaptureWarmupTicks) }
                            } else { 0 }
                            [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_CAPTURE_FAST_FORWARD_UNTIL',
                                "$fastForward", 'Process')
                            $started = [DateTime]::UtcNow
                            $ErrorActionPreference = 'Continue'
                            try {
                                if ($hostName -eq 'runtime') {
                                    & "$gameBin/CyberpunkRuntime.exe" "--api=$api" '--case=outskirt-encounter' '--hidden' `
                                        "--frames=$($frame+1)" "--width=$width" "--height=$height" `
                                        "--input-replay=$runtimeReplayPath" "--handshake=$handshake" *> $log
                                } else {
                                    $preview = if ($PacedBattle -or ($BattleStartup -and $phase -ne 'startup-transition')) { 'battle' } else { 'exploration' }
                                    $editorArgs = @("--project=$projectRoot/phlosion.project.json", "--renderer=$api", '--hidden',
                                        "--state-directory=$output/editor-state-$api-$aspect", "--frames=$($frame+1)",
                                        "--game-preview=$preview", '--play-game-preview', "--game-aspect=$($aspect.Replace('x', ':'))",
                                        "--input-replay=$editorReplayPath")
                                    if ($PacedBattle) { $editorArgs += '--fixed-delta=0.05' }
                                    elseif (!$BattleStartup) { $editorArgs += '--fixed-delta=0.016666667' }
                                    if (!$LegacyEditor) {
                                        $editorArgs += "--viewport-size=${width}x${height}"
                                        if ($BattleStartup) { $editorArgs += '--real-time-replay' }
                                    }
                                    & $editor @editorArgs *> $log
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
                            if ($AudioOutput) {
                                $audioState = Get-Content -LiteralPath $handshake -Raw | ConvertFrom-Json
                                if (-not $audioState.battle.encounter.audio_output_requested -or
                                    -not $audioState.battle.encounter.audio_device_ready) {
                                    throw "$label did not open an SDL audio output device"
                                }
                            }
                            Write-Host "PASS $label"
                        }
                    }
                }
            }
        }
    } finally { Pop-Location }
} finally {
    foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name, $previous[$name], 'Process') }
}
if ($BattleStartup -and -not $SkipReport) {
    $reportArgs = @($output)
    if ($OnlyAspect) { $reportArgs += @('--aspects', $OnlyAspect) }
    if ($OnlyRenderer) { $reportArgs += @('--apis', $OnlyRenderer) }
    if ($StartupClockOnly) {$reportArgs+='--clock-only'}
    $ErrorActionPreference='Continue'
    & py -3.13 (Join-Path $PSScriptRoot 'verify_battle_startup.py') @reportArgs
    $verifyExit=$LASTEXITCODE
    $ErrorActionPreference='Stop'
    if ($verifyExit -ne 0) { throw 'Battle startup clock verification failed' }
} elseif ($Confusion -and -not $SkipReport -and $OnlyPhase -in @('confusion-return', 'confusion-reaction-last', 'confusion-reaction-end', 'confusion-handoff')) {
    $reportArgs = @($output, '--phases', $OnlyPhase)
    if ($OnlyAspect) { $reportArgs += @('--aspects', $OnlyAspect) }
    if ($OnlyRenderer) { $reportArgs += @('--apis', $OnlyRenderer) }
    if ($RuntimeOnly) { $reportArgs += @('--hosts', 'runtime') }
    if ($EditorOnly) { $reportArgs += @('--hosts', 'editor') }
    & py -3.13 (Join-Path $PSScriptRoot 'verify_battle_reaction_completion.py') @reportArgs
    if ($LASTEXITCODE -ne 0) { throw 'Battle reaction completion verification failed' }
} elseif ($Confusion -and -not $SkipReport) {
    $reportArgs = @($output)
    if ($OnlyPhase) { $reportArgs += @('--phases', $OnlyPhase) }
    if ($OnlyAspect) { $reportArgs += @('--aspects', $OnlyAspect) }
    if ($OnlyRenderer) { $reportArgs += @('--apis', $OnlyRenderer) }
    if ($RuntimeOnly) { $reportArgs += @('--hosts', 'runtime') }
    if ($EditorOnly) { $reportArgs += @('--hosts', 'editor') }
    & py -3.13 (Join-Path $PSScriptRoot 'verify_confusion.py') @reportArgs
    if ($LASTEXITCODE -ne 0) { throw 'Confusion parity verification failed' }
} elseif ($OnlyPhase -in $knockoutPhases -and -not $SkipReport) {
    $reportArgs = @($output, '--phase', $OnlyPhase)
    if ($OnlyAspect) { $reportArgs += @('--aspects', $OnlyAspect) }
    if ($OnlyRenderer) { $reportArgs += @('--apis', $OnlyRenderer) }
    if ($RuntimeOnly) { $reportArgs += @('--hosts', 'runtime') }
    if ($EditorOnly) { $reportArgs += @('--hosts', 'editor') }
    & py -3.13 (Join-Path $PSScriptRoot 'verify_bite_lethal.py') @reportArgs
    if ($LASTEXITCODE -ne 0) { throw 'Lethal Bite verification failed' }
} elseif ($PacedBattle -and -not $SkipReport) {
    $reportArgs = @($output)
    if ($OnlyPhase) { $reportArgs += @('--phases', $OnlyPhase) }
    if ($OnlyAspect) { $reportArgs += @('--aspects', $OnlyAspect) }
    if ($OnlyRenderer) { $reportArgs += @('--apis', $OnlyRenderer) }
    if ($LegacyEditor) { $reportArgs += '--legacy-editor' }
    & py -3.13 (Join-Path $PSScriptRoot 'verify_bite_pacing.py') @reportArgs
    if ($LASTEXITCODE -ne 0) { throw 'Bite pacing verification failed' }
} elseif ($StatusViewport -and -not ($SkipReport -or $OnlyRenderer)) {
    & py -3.13 (Join-Path $PSScriptRoot 'verify_outskirt_battle_rules.py') $output '--status-viewport' $StatusViewport
    if ($LASTEXITCODE -ne 0) { throw 'Resized battle status verification failed' }
} elseif ($M2Scene) {
    if (-not ($SkipReport -or $OnlyRenderer -or $OnlyAspect -or $RuntimeOnly -or $EditorOnly)) {
        $reportArgs = @($output)
        if ($OnlyPhase) { $reportArgs += $OnlyPhase }
        if ($alignFieldStartup) { $reportArgs += '--aligned-replay' }
        & py -3.13 (Join-Path $PSScriptRoot 'verify_outskirt_m2_scene.py') @reportArgs
        if ($LASTEXITCODE -ne 0) { throw 'Outskirt M2 scene verification failed' }
    }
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
} elseif ($BattleCompletion -and -not $SkipReport) {
    & py -3.13 (Join-Path $PSScriptRoot 'verify_outskirt_battle_completion.py') $output --aligned-replay
    if ($LASTEXITCODE -ne 0) { throw 'Battle completion parity verification failed' }
} elseif ($BattleRules -and -not ($SkipReport -or $StatusViewport -or $RuntimeOnly -or $EditorOnly -or $OnlyRenderer -or $OnlyAspect) -and
          $OnlyPhase -notin @('result', 'battle-returned')) {
    $reportArgs = @($output)
    if ($OnlyPhase) { $reportArgs += @('--phases', $OnlyPhase) }
    $ErrorActionPreference = 'Continue'
    try {
        & py -3.13 (Join-Path $PSScriptRoot 'verify_outskirt_battle_rules.py') @reportArgs
        $verifyExit = $LASTEXITCODE
    } finally { $ErrorActionPreference = 'Stop' }
    if ($verifyExit -ne 0) { throw 'Interactive battle parity verification failed' }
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
    $reportArgs = @($output)
    if ($alignFieldStartup) { $reportArgs += '--aligned-replay' }
    & py -3.13 (Join-Path $PSScriptRoot 'verify_outskirt_encounter.py') @reportArgs
    if ($LASTEXITCODE -ne 0) { throw 'Outskirt encounter parity verification failed' }
}
