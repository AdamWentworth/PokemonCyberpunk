[CmdletBinding()]
param(
    [ValidateSet('Debug', 'RelWithDebInfo', 'Release')][string]$Configuration = 'Debug',
    [ValidateSet('opengl','vulkan','d3d12')][string]$Renderer = 'opengl',
    [ValidateSet('first-turn','second-turn','opponent','reset','subframe','starter','umbreon-damage')][string]$Case = 'first-turn',
    [ValidatePattern('^[A-Za-z0-9][A-Za-z0-9._-]*$')][string]$OutputSubdir,
    [ValidateSet('bite','confusion','moonlight','morning-sun','reflect','helping-hand','swift','quick-attack')][string[]]$Moves = @('bite','confusion'),
    [int[]]$Rates = @(15,30,60,120,144,240),
    [double[]]$SourceTicks = @(0,140,200,260,280),
    [double]$ResetAtSourceTick = 340,
    [switch]$DrawCapture,
    [switch]$PlanOnly,
    [switch]$SkipReport
)
$ErrorActionPreference = 'Stop'
if ($DrawCapture -and $Case -ne 'subframe') { throw '-DrawCapture is supported only for -Case subframe' }
if ($Case -eq 'umbreon-damage' -and ($Moves.Count -ne 1 -or $Moves[0] -ne 'bite')) {
    throw 'Umbreon damage probe requires -Moves bite'
}
$projectRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$engineRoot = (Resolve-Path (Join-Path $projectRoot '../../Phlosion/PhlosionEngine')).Path
$depot = 'D:/ProjectData/Research/PokemonColosseum'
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
    # This probe checks native simulation/sampling. The visual matrix separately
    # draws every affected phase on all APIs; no screenshots are claimed here.
    PHLOSION_BATTLE_CAPTURE_FAST_FORWARD_UNTIL = '2147483647'
    PHLOSION_BACKEND_SCREENSHOT_PATH = $null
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
    $anchor = if ($move -eq 'bite') { 1164 } else { 1684 }
    $ticks = $SourceTicks
    if ($Case -eq 'second-turn' -and -not $PSBoundParameters.ContainsKey('SourceTicks')) {
        $ticks = if ($move -eq 'bite') { @(1324,1404) } else { @(1824,1964) }
    }
    if ($Case -eq 'reset') {
        if ($ResetAtSourceTick -lt 280) { throw 'Reset after tick 280 or later to exercise an existing move-camera stream' }
        $ticks = @(0) + @($ticks | Where-Object { $_ -ne 0 })
    }
    $trials = if ($Case -eq 'reset') { @('fresh','reset') } else { @($Case) }
    foreach ($rate in $Rates) {
        foreach ($trial in $trials) {
            $events = @(New-KeyBurst (@('R') + $keys) 5)
            if ($Case -eq 'subframe') {
                # Menus consume one intent per fixed tick. At 240 Hz, give each
                # confirmation four render frames before sending the next one.
                $events = @(New-KeyBurst @('R') 5)
                for ($keyIndex = 0; $keyIndex -lt $keys.Count; ++$keyIndex) {
                    $events += @(New-KeyBurst @($keys[$keyIndex]) (6 + 4 * $keyIndex))
                }
            }
            $frameOffset = 0
            $points = @($ticks | ForEach-Object { @{tick=$_;stage='sample'} })
            if ($Case -eq 'second-turn') {
                if (@($ticks | Where-Object { $_ -le $anchor }).Count) { throw 'Second-turn samples must follow its command anchor' }
                # The command snapshot renders at 6 + steps; input on the next
                # replay frame starts resolution with its following fixed update.
                $events += @(New-KeyBurst $keys (6 + (Get-PresentationSteps $anchor $rate)))
                $points = @(@{tick=$anchor;stage='anchor'}) + $points
            } elseif ($trial -eq 'reset') {
                $frameOffset = Get-PresentationSteps $ResetAtSourceTick $rate
                # R suppresses this frame's update, so the second reset is a
                # fresh tick-zero render at 6 + frameOffset.
                $events += @(New-KeyBurst (@('R') + $keys) (5 + $frameOffset))
            }
            $replay = Join-Path $output "$move-$rate-$trial-replay.json"
            @{schema='phlosion-sdl-replay-v1';events=$events} |
                ConvertTo-Json -Depth 8 | Set-Content -Encoding UTF8 $replay
            foreach ($point in $points) {
                $tick = [double]$point.tick
                $frame = 6 + $frameOffset + (Get-PresentationSteps $tick $rate)
                $label = "$move-$rate-$trial-$($tick.ToString('0.##',[Globalization.CultureInfo]::InvariantCulture))"
                $records += @{move=$move;hz=$rate;source_ticks=$tick;trial=$trial;stage=$point.stage;
                    rules_path=$rulesPath;render_frame=$frame;path=(Join-Path $output "$label.json");replay=$replay;label=$label}
                if ($DrawCapture) { $records[-1].screenshot = Join-Path $output "$label.png" }
            }
        }
    }
}
$manifestData = @{schema='cyberpunk-camera-time-v1';renderer=$Renderer;case=$Case;draw_capture=[bool]$DrawCapture;records=$records}
if ($Case -eq 'reset') { $manifestData.reset_at_source_tick = $ResetAtSourceTick }
if ($PlanOnly) {
    $manifestData | ConvertTo-Json -Depth 8 | Set-Content -Encoding UTF8 (Join-Path $output 'plan.json')
    Write-Host "Planned $($records.Count) captures in $output; no native processes launched"
    return
}
$editor = "$engineRoot/build-presentation/$Configuration/PhlosionEditor.exe"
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
            if ($DrawCapture) {
                [Environment]::SetEnvironmentVariable('PHLOSION_BACKEND_SCREENSHOT_PATH',$record.screenshot,'Process')
                $drawFrom = [Math]::Max(0, [Math]::Floor($record.source_ticks - 8))
                [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_CAPTURE_FAST_FORWARD_UNTIL',"$drawFrom",'Process')
            }
            $delta = (1.0/$record.hz).ToString('R',[Globalization.CultureInfo]::InvariantCulture)
            $started = [DateTime]::UtcNow
            $ErrorActionPreference = 'Continue'
            try {
                & $editor "--project=$projectRoot/phlosion.project.json" "--renderer=$Renderer" '--hidden' `
                    "--state-directory=$output/editor-state" "--fixed-delta=$delta" "--frames=$($record.render_frame+1)" `
                    '--game-preview=battle' '--play-game-preview' '--game-aspect=16:9' `
                    "--input-replay=$($record.replay)" *> (Join-Path $output "$label.log")
                $nativeExitCode = $LASTEXITCODE
            } finally { $ErrorActionPreference = 'Stop' }
            if ($nativeExitCode -ne 0) { throw "$label exited $nativeExitCode; inspect its log" }
            $required = @($handshake)
            if ($DrawCapture) { $required += $record.screenshot }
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
    & py -3.13 (Join-Path $PSScriptRoot 'verify_battle_camera_time.py') $manifest
    if ($LASTEXITCODE -ne 0) { throw 'Camera time verification failed' }
}
