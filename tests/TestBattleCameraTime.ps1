param([string]$PythonExecutable)

$ErrorActionPreference = 'Stop'
$projectRoot = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..'))
$runId = 'harness-' + [Guid]::NewGuid().ToString('N')
function Check($Condition, [string]$Message) { if (-not $Condition) { throw $Message } }
foreach ($case in @('first-turn','second-turn','opponent','reset','subframe','starter','umbreon-damage')) {
    $options = @{Case=$case;Renderer='d3d12';PlanOnly=$true;OutputSubdir="$runId-$case"}
    if ($case -eq 'umbreon-damage') { $options.Moves=@('bite') }
    elseif ($case -eq 'starter') { $options.Moves=@('quick-attack','swift') }
    elseif ($case -eq 'subframe') { $options.Moves=@('confusion') }
    & (Join-Path $projectRoot 'tools/Verify-Battle-Camera-Time.ps1') @options
    $plan = Get-Content -Raw -LiteralPath (Join-Path $projectRoot "artifacts/battle-camera-time/d3d12/$runId-$case/plan.json") | ConvertFrom-Json
    foreach ($replayPath in @($plan.records.replay | Sort-Object -Unique)) {
        $events = (Get-Content -Raw -LiteralPath $replayPath | ConvertFrom-Json).events
        $pressed = @($events | Where-Object down)
        $rate = @($plan.records | Where-Object replay -eq $replayPath)[0].hz
        Check ($pressed.Count -gt 1) "Missing selection inputs: $case"
        Check (@($pressed | Group-Object frame | Where-Object Count -gt 1).Count -eq 0) "Merged same-frame intents: $case"
        $menuIntents = @($pressed | Where-Object key -ne 'R')
        for ($index=1; $index -lt $menuIntents.Count; ++$index) {
            Check ($menuIntents[$index].frame - $menuIntents[$index-1].frame -ge [Math]::Max(1,[Math]::Ceiling($rate/60.0))) "Intents merge inside one fixed tick: $case/$rate"
        }
        foreach ($direction in @($pressed | Where-Object key -in @('Up','Down','Left','Right'))) {
            $released = @($events | Where-Object { $_.key -eq $direction.key -and -not $_.down -and $_.frame -ge $direction.frame })[0]
            Check ($released.frame -gt $direction.frame) "Direction released before a consumed update: $case"
        }
        foreach ($record in @($plan.records | Where-Object replay -eq $replayPath)) {
            Check ($record.render_frame -gt 0 -and $record.render_frame -lt 10000) 'Invalid capture frame/replay budget'
            Check ($record.battle_ticks -ge 0) 'Invalid battle clock'
            if ($case -in @('opponent','umbreon-damage','starter')) {
                Check ($record.action_offset_ticks -eq 0) "Fast fixture actor must resolve first: $case"
            }
        }
    }
}
try {
    & (Join-Path $projectRoot 'tools/Verify-Battle-Camera-Time.ps1') -PlanOnly -Moves confusion -Rates 240 -SourceTicks 2500 -OutputSubdir "$runId-too-long"
    throw 'Oversized replay was not rejected during planning'
} catch {
    if ($_.Exception.Message -notlike '*10000-frame SDL replay budget*') { throw }
}
$oracle = Join-Path $PSScriptRoot 'test_battle_camera_time.py'
if ($PythonExecutable) {
    & $PythonExecutable $oracle
} else {
    & py -3.13 $oracle
}
if ($LASTEXITCODE -ne 0) { throw 'Camera timing oracle regression failed' }
Write-Host 'PASS camera replay scheduling and fail-closed timing oracle'
