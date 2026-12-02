[CmdletBinding()]
param(
    [ValidateSet('Debug', 'RelWithDebInfo', 'Release')][string]$Configuration = 'RelWithDebInfo',
    [ValidateSet('vulkan','d3d12')][string]$Renderer = (@(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1")))[0],
    [ValidateSet('first-turn','second-turn','opponent','reset','subframe','starter','umbreon-damage')][string]$Case = 'first-turn',
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9._-]*$')][string]$OutputSubdir,
    [ValidateSet('bite','confusion','moonlight','morning-sun','reflect','helping-hand','swift','quick-attack')][string[]]$Moves = @('bite','confusion'),
    [int[]]$Rates = @(15,30,60,120,144,240),
    [double[]]$SourceTicks = @(0,140,200,260,280),
    [double]$ResetAtSourceTick = 340,
    [switch]$DrawCapture,
    [switch]$PlanOnly,
    [switch]$LegacyEditor,
    [switch]$SkipReport
)
$ErrorActionPreference = 'Stop'
if ($DrawCapture -and $Case -ne 'subframe') { throw '-DrawCapture is supported only for -Case subframe' }
if ($Case -eq 'umbreon-damage' -and ($Moves.Count -ne 1 -or $Moves[0] -ne 'bite')) {
    throw 'Umbreon damage probe requires -Moves bite'
}
if ($Case -ne 'starter' -and @($Moves | Where-Object { $_ -notin @('bite','confusion') }).Count) {
    throw 'Use -Case starter to probe shipped starter moves other than Bite/Confusion'
}
$projectRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$engineRoot = (Resolve-Path (Join-Path $projectRoot '../../Phlosion/PhlosionEngine')).Path
. (Join-Path $PSScriptRoot 'CyberpunkContent.ps1')
$paths = Get-CyberpunkContentPaths -ProjectRoot $projectRoot -Configuration $Configuration
$depot = 'D:/Projects/Research/Pokemon/Colosseum'
$output = Join-Path $projectRoot "artifacts/battle-camera-time/$Renderer"
if ($OutputSubdir) { $output = Join-Path $output $OutputSubdir }
elseif ($Case -ne 'first-turn') { $output = Join-Path $output $Case }
if ($Case -eq 'subframe') {
    if (-not $PSBoundParameters.ContainsKey('Rates')) { $Rates = @(240) }
    if (@($Rates).Count -ne 1 -or $Rates[0] -ne 240) { throw 'Subframe requires -Rates @(240)' }
    if (-not $PSBoundParameters.ContainsKey('SourceTicks')) { $SourceTicks = @(260,260.25,260.5,260.75) }
}
foreach ($rate in $Rates) {
    if ($rate -notin @(15,30,60,120,144,240)) { throw "Unsupported probe rate $rate" }
}
if (-not $Rates.Count -or -not $Moves.Count -or -not $SourceTicks.Count) { throw 'Probe lists must not be empty' }
if (@($Rates | Select-Object -Unique).Count -ne $Rates.Count -or
    @($Moves | Select-Object -Unique).Count -ne $Moves.Count -or
    @($SourceTicks | Select-Object -Unique).Count -ne $SourceTicks.Count) { throw 'Probe lists must not contain duplicates' }
foreach ($sampleTick in $SourceTicks) {
    if ($sampleTick -lt 0 -or [double]::IsNaN($sampleTick) -or [double]::IsInfinity($sampleTick)) { throw 'Sample ticks must be finite and nonnegative' }
}
New-Item -ItemType Directory -Force $output | Out-Null
$inputs = @{
    PHLOSION_OUTSKIRT_BATTLE_GLB = "$depot/OutskirtStand/output/outskirt_battle_engine.glb"
    PHLOSION_OUTSKIRT_WES_GLB = "$depot/Wes/jacket/output/wes_field_controller_loops.glb"
    PHLOSION_BATTLE_SCENE_JSON = "$projectRoot/config/scenes/outskirt_battle_preview.json"
    PHLOSION_BATTLE_CAST_ROOT = 'D:/ProjectData/Games/PokemonCyberpunk/BattlePreview'
    PHLOSION_BATTLE_POKEMON_ROOT = $projectRoot
    PHLOSION_BATTLE_POKEMON_PLUGIN = "$projectRoot/.phlosion/editor/$Configuration/PokemonModelRuntime.dll"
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
    PHLOSION_BATTLE_VFX_PLUGIN = "$projectRoot/build/$Configuration/CyberpunkBattleVfx.dll"
    PHLOSION_VFX_LIBRARY_ROOT = "$projectRoot/../../VFX/VFXLibrary"
    PHLOSION_BATTLE_RULES_PLUGIN = "$projectRoot/build/$Configuration/CyberpunkBattleRules.dll"
    PHLOSION_BATTLE_RULES_JSON = "$projectRoot/tests/fixtures/legacy_battle_rules.json"
    PHLOSION_EXPLORATION_CASE = 'outskirt-battle'
    PHLOSION_EXPLORATION_AUTOMATION = '1'
    PHLOSION_BATTLE_SKIP_ARRIVAL = '1'
    PHLOSION_EXPLORATION_API = $Renderer
    PHLOSION_BATTLE_AUDIO_OUTPUT = '0'
    PHLOSION_WEATHER_AUDIO_OUTPUT = '0'
    PHLOSION_FIELD_UI_ROOT = $paths.FieldUiRoot
    PHLOSION_FIELD_PROFILE_JSON = Join-Path $projectRoot 'config/scenes/outskirt_field_menu.json'
    # This probe checks native simulation/sampling. The visual matrix separately
    # draws every affected phase on all APIs; no screenshots are claimed here.
    PHLOSION_BATTLE_CAPTURE_FAST_FORWARD_UNTIL = '2147483647'
    PHLOSION_BACKEND_SCREENSHOT_PATH = $null
    PHLOSION_BACKEND_SCREENSHOT_DEFER = '0'
}
if ($Case -eq 'second-turn') {
    $rules = Get-Content -LiteralPath $inputs.PHLOSION_BATTLE_RULES_JSON -Raw | ConvertFrom-Json
    foreach ($pokemon in $rules.pokemon) { $pokemon.max_hp = 999 }
    $rulesPath = Join-Path $output 'second-turn-rules.json'
    $rules | ConvertTo-Json -Depth 20 | Set-Content -Encoding UTF8 -LiteralPath $rulesPath
    $inputs.PHLOSION_BATTLE_RULES_JSON = $rulesPath.Replace('\','/')
}
function Get-PresentationSteps([double]$Tick, [int]$Rate) {
    $steps = $Rate * $Tick / 60.0
    if ($Tick -lt 0 -or [double]::IsNaN($steps) -or [double]::IsInfinity($steps) -or
        [Math]::Abs($steps - [Math]::Round($steps)) -gt 1e-8) {
        throw "Tick $Tick is not an exact nonnegative presentation frame at $Rate Hz"
    }
    return [int][Math]::Round($steps)
}
function New-KeyBurst([string[]]$Keys, [int]$Frame) {
    foreach ($key in $Keys) {
        @{frame=$Frame;type='key';key=$key;down=$true}
        @{frame=$Frame;type='key';key=$key;down=$false}
    }
}
function New-MenuInputs([string[]]$Keys, [int]$Frame, [int]$Rate, [int]$StepTicks) {
    $stride = Get-PresentationSteps $StepTicks $Rate
    for ($index = 0; $index -lt $Keys.Count; ++$index) {
        $pressed = $Frame + $stride * $index
        $released = if ($Keys[$index] -in @('Up','Down','Left','Right')) { $pressed + $stride } else { $pressed }
        @{frame=$pressed;type='key';key=$Keys[$index];down=$true}
        @{frame=$released;type='key';key=$Keys[$index];down=$false}
    }
}
$records = @()
foreach ($move in $Moves) {
    $rulesPath = $inputs.PHLOSION_BATTLE_RULES_JSON
    if ($Case -eq 'starter') {
        $rules = Get-Content "$projectRoot/config/scenes/outskirt_willie_battle_rules.json" -Raw | ConvertFrom-Json
        $definition = @($rules.pokemon[0].moves + $rules.pokemon[1].moves | Where-Object {
            $_.name.ToLowerInvariant().Replace(' ','-') -eq $move
        })[0]
        if (-not $definition) { throw "Missing shipped definition $move" }
        foreach ($pokemon in $rules.pokemon) {
            $pokemon.max_hp = 999
            $pokemon | Add-Member -NotePropertyName hp -NotePropertyValue 400
            $pokemon.speed = 1
            $pokemon.moves = @(@{name='Wait';type='normal';category='physical';power=1;accuracy=100;pp=99;priority=-6})
        }
        $rules.pokemon[0].moves = @($definition)
        $rules.pokemon[0].speed = 999
        $rulesPath = Join-Path $output "$move-starter-rules.json"
        $rules | ConvertTo-Json -Depth 20 | Set-Content -Encoding UTF8 -LiteralPath $rulesPath
    }
    if ($Case -in @('opponent','umbreon-damage')) {
        $rules = Get-Content -LiteralPath $rulesPath -Raw | ConvertFrom-Json
        foreach ($pokemon in $rules.pokemon) { $pokemon.max_hp = 999 }
        $sourceActor = if ($move -eq 'bite') { 0 } else { 1 }
        $rules.pokemon[3].moves[0] = $rules.pokemon[$sourceActor].moves[0]
        $rules.pokemon[3].speed = 999
        if ($Case -eq 'umbreon-damage') { $rules.pokemon[1] | Add-Member -NotePropertyName hp -NotePropertyValue 0 -Force }
        $rulesPath = Join-Path $output "$move-opponent-rules.json"
        $rules | ConvertTo-Json -Depth 20 | Set-Content -Encoding UTF8 -LiteralPath $rulesPath
    }
    $keys = if ($move -eq 'bite') {
        @('Return','Return','Return','Return','Down','Return','Down','Return')
    } else { @('Return','Return','Return','Return','Return','Return') }
    if ($Case -eq 'umbreon-damage') { $keys = @('Return','Return','Return') }
    if ($Case -eq 'starter') {
        $keys = @('Return','Return')
        if ($definition.category -ne 'status' -and $move -ne 'swift') { $keys += 'Return' }
        $keys += @('Return','Return','Return')
    }
    $ticks = $SourceTicks
    if ($Case -eq 'starter' -and $move -eq 'quick-attack' -and -not $PSBoundParameters.ContainsKey('SourceTicks')) {
        $ticks = @(0,120,200,240)
    }
    if ($Case -eq 'second-turn' -and -not $PSBoundParameters.ContainsKey('SourceTicks')) {
        $ticks = @(140,260)
    }
    if ($Case -eq 'reset') {
        if ($ResetAtSourceTick -lt 280) { throw 'Reset after tick 280 or later to exercise an existing move-camera stream' }
        $ticks = @(0) + @($ticks | Where-Object { $_ -ne 0 })
    }
    $trials = if ($Case -eq 'reset') { @('fresh','reset') } else { @($Case) }
    # Twenty source ticks are an exact render-frame interval at every supported
    # rate, including 15 and 144 Hz. Selection then consumes the same rules ticks
    # and camera RNG at all rates. Preserve the established 240 Hz subframe replay.
    $selectionStep = if ($Case -eq 'subframe') { 1 } else { 20 }
    $selectionTicks = ($keys.Count - 1) * $selectionStep
    $anchor = $selectionTicks + 1800
    $actionOffset = if ($move -eq 'bite' -and $Case -in @('first-turn','second-turn','reset','subframe')) { 24 } else { 0 }
    $expectedActor = if ($Case -in @('opponent','umbreon-damage')) { 3 } elseif ($Case -eq 'starter' -or $move -eq 'bite') { 0 } else { 1 }
    $expectedTargets = if ($Case -eq 'umbreon-damage') { @(0) } elseif ($Case -eq 'opponent') { @(1) }
        elseif ($Case -eq 'starter' -and $move -in @('moonlight','morning-sun')) { @(0) }
        elseif ($Case -eq 'starter' -and $move -eq 'helping-hand') { @(1) }
        elseif ($Case -eq 'starter' -and $move -eq 'reflect') { @(0,1) }
        elseif ($Case -eq 'starter' -and $move -eq 'swift') { @(2,3) } else { @(2) }
    foreach ($rate in $Rates) {
        foreach ($trial in $trials) {
            $events = @(New-KeyBurst @('R') 5) + @(New-MenuInputs $keys 6 $rate $selectionStep)
            $frameOffset = 0
            $origin = $selectionTicks
            if ($Case -eq 'second-turn') {
                $events += @(New-MenuInputs $keys (6 + (Get-PresentationSteps $anchor $rate)) $rate $selectionStep)
                $origin += $anchor
            } elseif ($trial -eq 'reset') {
                $frameOffset = Get-PresentationSteps ($origin + $ResetAtSourceTick) $rate
                $events += @(New-KeyBurst @('R') (5 + $frameOffset))
                $events += @(New-MenuInputs $keys (6 + $frameOffset) $rate $selectionStep)
            }
            $points = @(@{tick=$origin;source=0;stage='seed'})
            if ($Case -eq 'second-turn') { $points += @{tick=$anchor;source=0;stage='anchor'} }
            if ($trial -eq 'reset') {
                $points += @{tick=$origin + $ResetAtSourceTick - 60.0/$rate;source=$ResetAtSourceTick - 60.0/$rate;stage='before-reset';offset=0}
            }
            foreach ($tick in $ticks) {
                if ($tick -eq 0) { $points += @{tick=0;source=0;stage='reset'} }
                else {
                    $battleTick = if ($Case -eq 'subframe') { $tick } else { $origin + $tick }
                    $stage = if ($Case -eq 'starter' -and $move -eq 'swift' -and $tick -eq 580) { 'handoff' } else { 'sample' }
                    $points += @{tick=$battleTick;source=$tick;stage=$stage}
                }
            }
            $replay = Join-Path $output "$move-$rate-$trial-replay.json"
            if (!$LegacyEditor) {
                # This plan indexes presented frames. Qt dispatches replay
                # frame zero before the first Game render.
                foreach ($event in $events) { $event.frame += 1 }
            }
            @{schema='phlosion-sdl-replay-v1';events=$events} |
                ConvertTo-Json -Depth 8 | Set-Content -Encoding UTF8 $replay
            foreach ($point in $points) {
                $offset = if ($point.ContainsKey('offset')) { $point.offset } else { $frameOffset }
                $frame = 6 + $offset + (Get-PresentationSteps $point.tick $rate)
                if ($frame + 1 -gt 10000) { throw "Capture frame $frame exceeds the 10000-frame SDL replay budget; request an earlier sample" }
                $label = "$move-$rate-$trial-$($point.stage)-$(([double]$point.source).ToString('0.########',[Globalization.CultureInfo]::InvariantCulture))"
                $records += @{move=$move;hz=$rate;source_ticks=$point.source;battle_ticks=$point.tick;trial=$trial;stage=$point.stage;
                    resolution_origin_tick=$origin;action_offset_ticks=$actionOffset;expected_actor=$expectedActor;
                    expected_targets=@($expectedTargets);expected_turn=$(if ($Case -eq 'second-turn') { 2 } else { 1 });
                    rules_path=$rulesPath;render_frame=$frame;path=(Join-Path $output "$label.json");replay=$replay;label=$label}
                if ($DrawCapture -and $point.stage -eq 'sample') { $records[-1].screenshot = Join-Path $output "$label.png" }
            }
        }
    }
}
$manifestData = @{schema='cyberpunk-camera-time-v2';renderer=$Renderer;case=$Case;draw_capture=[bool]$DrawCapture;
    sample_clock=$(if ($Case -eq 'subframe') { 'battle' } else { 'resolution' });
    editor_host=$(if ($LegacyEditor) {'legacy'} else {'qt'}); records=$records}
if ($Case -eq 'reset') { $manifestData.reset_at_source_tick = $ResetAtSourceTick }
if ($PlanOnly) {
    $manifestData | ConvertTo-Json -Depth 8 | Set-Content -Encoding UTF8 (Join-Path $output 'plan.json')
    Write-Host "Planned $($records.Count) captures in $output; no native processes launched"
    return
}
$editor = if ($LegacyEditor) {
    Join-Path $engineRoot "build-presentation/$Configuration/PhlosionEditor.exe"
} else {
    Join-Path $engineRoot "build/$Configuration/qt-editor/PhlosionQtEditor.exe"
}
if (!(Test-Path -LiteralPath $editor -PathType Leaf)) { throw "Build the requested editor first. Expected $editor" }
foreach ($name in @('CyberpunkEditorPlugin.dll','PokemonModelRuntime.dll')) {
    if (-not (Test-Path "$projectRoot/.phlosion/editor/$Configuration/$name")) {
        throw "Stage the current editor/provider with tools/Launch-Editor.ps1: missing $name"
    }
}
if ((Get-FileHash "$projectRoot/build/$Configuration/CyberpunkEditorPlugin.dll").Hash -ne
    (Get-FileHash "$projectRoot/.phlosion/editor/$Configuration/CyberpunkEditorPlugin.dll").Hash) {
    throw 'Staged game plugin is stale; run tools/Launch-Editor.ps1'
}
$names = @($inputs.Keys) + @('PHLOSION_EXPLORATION_HANDSHAKE','PHLOSION_BACKEND_SCREENSHOT_FRAME')
$previous = @{}
foreach ($name in $names) { $previous[$name] = [Environment]::GetEnvironmentVariable($name,'Process') }
try {
    foreach ($name in $inputs.Keys) { [Environment]::SetEnvironmentVariable($name,$inputs[$name],'Process') }
    Push-Location $engineRoot
    try {
        foreach ($record in $records) {
            $label = $record.label
            $handshake = $record.path
            [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_RULES_JSON',$record.rules_path,'Process')
            [Environment]::SetEnvironmentVariable('PHLOSION_EXPLORATION_HANDSHAKE',$handshake,'Process')
            [Environment]::SetEnvironmentVariable('PHLOSION_BACKEND_SCREENSHOT_FRAME',"$($record.render_frame)",'Process')
            if ($record.screenshot) {
                [Environment]::SetEnvironmentVariable('PHLOSION_BACKEND_SCREENSHOT_PATH',$record.screenshot,'Process')
                $drawFrom = [Math]::Max(0, [Math]::Floor($record.battle_ticks - 8))
                [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_CAPTURE_FAST_FORWARD_UNTIL',"$drawFrom",'Process')
            } else {
                [Environment]::SetEnvironmentVariable('PHLOSION_BACKEND_SCREENSHOT_PATH',$null,'Process')
                [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_CAPTURE_FAST_FORWARD_UNTIL','2147483647','Process')
            }
            $delta = (1.0/$record.hz).ToString('R',[Globalization.CultureInfo]::InvariantCulture)
            $started = [DateTime]::UtcNow
            $ErrorActionPreference = 'Continue'
            try {
                $arguments = @("--project=$projectRoot/phlosion.project.json", "--renderer=$Renderer", '--hidden',
                    "--state-directory=$output/editor-state", "--fixed-delta=$delta", "--frames=$($record.render_frame+1)",
                    '--game-preview=battle', '--play-game-preview', '--game-aspect=16:9', "--input-replay=$($record.replay)")
                if (!$LegacyEditor) { $arguments += '--viewport-size=832x468' }
                & $editor @arguments *> (Join-Path $output "$label.log")
                $nativeExitCode = $LASTEXITCODE
            } finally { $ErrorActionPreference = 'Stop' }
            if ($nativeExitCode -ne 0) { throw "$label exited $nativeExitCode; inspect its log" }
            $required = @($handshake)
            if ($record.screenshot) { $required += $record.screenshot }
            foreach ($path in $required) {
                if (-not (Test-Path $path) -or (Get-Item $path).LastWriteTimeUtc -lt $started) {
                    throw "Missing/stale timing capture $path"
                }
            }
            Write-Host "Captured $label"
        }
    } finally { Pop-Location }
} finally {
    foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name,$previous[$name],'Process') }
}
$manifest = Join-Path $output 'manifest.json'
$manifestData |
    ConvertTo-Json -Depth 8 | Set-Content -Encoding UTF8 $manifest
if (-not $SkipReport) {
    $ErrorActionPreference = 'Continue'
    try { & py -3.13 (Join-Path $PSScriptRoot 'verify_battle_camera_time.py') $manifest; $verifyExit = $LASTEXITCODE }
    finally { $ErrorActionPreference = 'Stop' }
    if ($verifyExit -ne 0) { throw 'Camera time verification failed' }
}
