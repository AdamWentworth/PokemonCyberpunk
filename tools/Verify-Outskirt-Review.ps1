[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Package,
    [Parameter(Mandatory)][string]$OutputRoot,
    [ValidateSet('d3d12','vulkan')][string]$OnlyRenderer,
    [ValidateSet('field','summary','battle','move')][string]$OnlyCase
)
$ErrorActionPreference = 'Stop'
$project = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$source = (Resolve-Path -LiteralPath $Package).Path
$output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
$sourcePrefix = $source.TrimEnd('\') + '\'
if ((Test-Path -LiteralPath $output) -or $output.StartsWith($sourcePrefix, [StringComparison]::OrdinalIgnoreCase)) {
    throw 'Choose a new evidence folder outside the review package.'
}
$destination = New-Item -ItemType Directory -Path $output
$working = New-Item -ItemType Directory -Path (Join-Path $destination.FullName 'Working Directory')
$copy = Join-Path $destination.FullName 'Relocated Outskirt Review'
$renderers = if ($OnlyRenderer) { & "$PSScriptRoot/Get-ProjectRenderers.ps1" -Requested @($OnlyRenderer) }
    else { & "$PSScriptRoot/Get-ProjectRenderers.ps1" }
$cases = [ordered]@{
    field = @{ Frame=5; Mode='overworld'; Replay='idle.json' }
    summary = @{ Frame=195; Mode='overworld'; Replay="$project/tests/field_summary_replay.json" }
    battle = @{ Frame=120; Mode='battle'; Replay="$project/tests/outskirt_encounter_replay.json" }
    move = @{ Frame=556; Mode='battle'; Replay="$project/tests/outskirt_battle_rules_replay.json" }
}
$cases.field.Replay = Join-Path $destination.FullName $cases.field.Replay
[IO.File]::WriteAllText($cases.field.Replay, '{"schema":"phlosion-sdl-replay-v1","events":[]}')
$environment = @{}
$inherited = (Get-ChildItem Env: | Where-Object Name -Match '^(PHLOSION_|CYBERPUNK_)').Name
$variables = (@($inherited) + @('PATH', 'SDL_AUDIODRIVER', 'PHLOSION_BACKEND_SCREENSHOT_FRAME',
    'PHLOSION_BACKEND_SCREENSHOT_PATH', 'PHLOSION_BACKEND_SCREENSHOT_DEFER', 'PHLOSION_BATTLE_SKIP_ARRIVAL',
    'PHLOSION_EXPLORATION_AUTOMATION') | Where-Object { $_ }) | Sort-Object -Unique
foreach ($name in $variables) { $environment[$name] = [Environment]::GetEnvironmentVariable($name, 'Process') }

function Confirm-Layout($actual, $expected, [string]$label) {
    if ($actual.schema -ne $expected.schema) { throw "$label used the wrong station layout schema." }
    foreach ($center in 'arena_center','field_center') {
        for ($axis = 0; $axis -lt 2; $axis++) {
            if ([Math]::Abs($actual.$center[$axis] - $expected.$center[$axis]) -gt 0.00001) {
                throw "$label changed the saved $center."
            }
        }
    }
    foreach ($group in 'boundary','marker_posts') {
        $saved = @($expected.$group | Where-Object { $_ })
        $rendered = @($actual.$group | Where-Object { $_ })
        if ($saved.Count -ne $rendered.Count) { throw "$label used the wrong number of $group." }
        for ($index = 0; $index -lt $saved.Count; $index++) {
            if ($saved[$index].id -ne $rendered[$index].id -or
                [Math]::Abs($saved[$index].position[0] - $rendered[$index].position[0]) -gt 0.00001 -or
                [Math]::Abs($saved[$index].position[1] - $rendered[$index].position[1]) -gt 0.00001) {
                throw "$label changed the saved position of $($saved[$index].id)."
            }
        }
    }
}

try {
    Copy-Item -LiteralPath $source -Destination $copy -Recurse
    & py -3.13 "$PSScriptRoot/export_outskirt_review.py" verify $copy
    if ($LASTEXITCODE -ne 0) { throw 'The relocated review inventory did not verify.' }
    $executables = @(Get-ChildItem -LiteralPath $copy -Filter '*.exe' -File)
    if ($executables.Count -ne 1 -or $executables[0].Name -ne 'CyberpunkRuntime.exe' -or
        (Get-ChildItem -LiteralPath $copy -Filter 'Qt*.dll' -File)) {
        throw 'The review should contain the game runtime and its standalone dependencies.'
    }
    $launcher = Join-Path $copy 'Play Outskirt Stand.cmd'
    $layout = Get-Content -LiteralPath (Join-Path $copy 'config/scenes/outskirt_station_layout.json') -Raw | ConvertFrom-Json
    $cast = Get-Content -LiteralPath (Join-Path $copy 'config/scenes/outskirt_battle_preview.json') -Raw | ConvertFrom-Json
    $stationWes = $cast.actors[4].station_character
    $model = Join-Path $copy '.phlosion/characters/wes-v004/wes.glb'
    if ($stationWes.model -ne 'wes.glb' -or (Get-FileHash -LiteralPath $model -Algorithm SHA256).Hash -ne $stationWes.sha256) {
        throw 'The station character differs from the trainer published with the review.'
    }
    foreach ($name in $variables) { [Environment]::SetEnvironmentVariable($name, $null, 'Process') }
    $env:PATH = "$env:SystemRoot/System32;$env:SystemRoot"
    $env:SDL_AUDIODRIVER = 'dummy'
    $env:PHLOSION_BACKEND_SCREENSHOT_DEFER = '0'
    Push-Location $working.FullName
    try {
        foreach ($renderer in $renderers) {
            foreach ($phase in $cases.Keys) {
                if ($OnlyCase -and $OnlyCase -ne $phase) { continue }
                $case = $cases[$phase]
                $label = "$renderer-$phase"
                $log = Join-Path $destination.FullName "$label.log"
                $statePath = Join-Path $destination.FullName "$label.json"
                $env:PHLOSION_BACKEND_SCREENSHOT_PATH = Join-Path $destination.FullName "$label.png"
                $env:PHLOSION_BACKEND_SCREENSHOT_FRAME = [string]$case.Frame
                $env:PHLOSION_BATTLE_SKIP_ARRIVAL = if ($phase -eq 'move') { '1' } else { '0' }
                $env:PHLOSION_EXPLORATION_AUTOMATION = if ($phase -eq 'move') { '1' } else { '0' }
                $ErrorActionPreference = 'Continue'
                try {
                    & $launcher "--api=$renderer" --hidden --width=640 --height=360 "--frames=$($case.Frame + 1)" `
                        "--input-replay=$($case.Replay)" "--handshake=$statePath" *> $log
                    $code = $LASTEXITCODE
                } finally { $ErrorActionPreference = 'Stop' }
                if ($code -ne 0 -or !(Test-Path -LiteralPath $statePath -PathType Leaf) -or
                    !(Test-Path -LiteralPath $env:PHLOSION_BACKEND_SCREENSHOT_PATH -PathType Leaf)) {
                    throw "$label failed with exit code $code. See $log"
                }
                $seen = Get-Content -LiteralPath $statePath -Raw | ConvertFrom-Json
                if ($seen.api -ne $renderer -or $seen.mode -ne $case.Mode -or $seen.render_frame -ne $case.Frame) {
                    throw "$label reported the wrong renderer, game mode or capture frame. See $statePath"
                }
                Confirm-Layout $seen.exploration.layout $layout $label
                if ($seen.animation.model -ne $stationWes.model -or
                    $seen.animation.hair_wind.guided_feathers -ne 3529 -or
                    !$seen.animation.cloth -or $seen.animation.cloth.peak_pin_error_m -ne 0) {
                    throw "$label loaded the wrong station player or lost hair or cloth motion. See $statePath"
                }
                if ($case.Mode -eq 'battle' -and
                    ($seen.battle.actors[4].model -ne $stationWes.model -or
                     $seen.battle.trainer_hair.guided_feathers -ne $seen.animation.hair_wind.guided_feathers)) {
                    throw "$label loaded the wrong trainer or hair profile. See $statePath"
                }
                if ($phase -eq 'summary' -and
                    ($seen.exploration.field_menu.screen -ne 'summary' -or !$seen.exploration.field_summary_model.rendered -or
                        $seen.exploration.field_summary_model.name -ne 'Umbreon')) {
                    throw "$label did not render the native party summary model. See $statePath"
                }
                if ($phase -eq 'move' -and
                    ($seen.battle.rules.current_action.move -ne 'Bite' -or !$seen.battle.encounter.bite_damage_vfx_active)) {
                    throw "$label did not render the pinned Bite impact. See $statePath"
                }
                Write-Output "PASS $label at frame $($case.Frame)"
            }
        }
    } finally { Pop-Location }
} finally {
    foreach ($name in $variables) { [Environment]::SetEnvironmentVariable($name, $environment[$name], 'Process') }
    if (Test-Path -LiteralPath $copy -PathType Container) {
        $candidate = Get-Item -LiteralPath $copy -Force
        if ($candidate.FullName -eq $copy -and $candidate.Parent.FullName -eq $destination.FullName -and
            !(($candidate.Attributes -band [IO.FileAttributes]::ReparsePoint) -or
                (Get-ChildItem -LiteralPath $copy -Recurse -Force -Attributes ReparsePoint))) {
            Remove-Item -LiteralPath $candidate.FullName -Recurse -Force
        }
    }
}
