[CmdletBinding()]
param(
    [ValidateSet('Debug','RelWithDebInfo')][string]$Configuration = 'RelWithDebInfo',
    [string]$OnlyCase = '',
    [ValidateSet('opengl','vulkan','d3d12')][string]$OnlyRenderer = '',
    [ValidateSet('16x9','21x9')][string]$OnlyAspect = '',
    [switch]$RuntimeOnly,
    [switch]$SkipReport,
    [switch]$UsePreparedFixtures
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$output = Join-Path $root 'artifacts/starter-moves'
if (-not $UsePreparedFixtures) {
    & py -3.13 (Join-Path $PSScriptRoot 'starter_move_fixtures.py') $root $output
    if ($LASTEXITCODE -ne 0) { throw 'Could not prepare starter fixtures' }
}
$cases = Get-Content (Join-Path $output 'cases.json') -Raw | ConvertFrom-Json
if ($OnlyCase) { $cases = @($cases | Where-Object { $_.name -eq $OnlyCase }); if (-not $cases.Count) { throw "Unknown case $OnlyCase" } }
foreach ($case in $cases) {
    $arguments = @{
        Configuration = $Configuration; BattleRules = $true; SkipReport = $true
        OnlyPhase = 'resolving'; RulesOverride = $case.rules; ReplayOverride = $case.replay
        FrameOverride = $case.frame; OutputOverride = (Join-Path $output $case.name)
    }
    if ($OnlyRenderer) { $arguments.OnlyRenderer = $OnlyRenderer }
    if ($OnlyAspect) { $arguments.OnlyAspect = $OnlyAspect }
    if ($RuntimeOnly) { $arguments.RuntimeOnly = $true }
    & (Join-Path $PSScriptRoot 'Verify-Outskirt-Encounter.ps1') @arguments
}
if (-not $SkipReport) {
    $reportArgs = @($output)
    if ($OnlyCase) { $reportArgs += @('--case', $OnlyCase) }
    if ($OnlyRenderer) { $reportArgs += @('--api', $OnlyRenderer) }
    if ($OnlyAspect) { $reportArgs += @('--aspect', $OnlyAspect) }
    if ($RuntimeOnly) { $reportArgs += '--runtime-only' }
    & py -3.13 (Join-Path $PSScriptRoot 'verify_starter_moves.py') @reportArgs
    if ($LASTEXITCODE -ne 0) { throw 'Starter move visual/state contracts failed' }
}
