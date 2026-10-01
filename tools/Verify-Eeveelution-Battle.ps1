[CmdletBinding()]
param(
    [ValidateSet('Debug','RelWithDebInfo')][string]$Configuration = 'RelWithDebInfo',
    [string]$OnlyCase = '',
    [ValidateSet('opengl','vulkan','d3d12')][string]$OnlyRenderer = '',
    [switch]$RuntimeOnly
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$output = Join-Path $root 'artifacts/eeveelution-battle'
& py -3.13 (Join-Path $PSScriptRoot 'eeveelution_battle_fixtures.py') $root $output
if ($LASTEXITCODE -ne 0) { throw 'Could not prepare Eeveelution fixtures' }
$cases = Get-Content (Join-Path $output 'cases.json') -Raw | ConvertFrom-Json
if ($OnlyCase) { $cases = @($cases | Where-Object name -eq $OnlyCase) }
if (-not $cases.Count) { throw 'Unknown Eeveelution fixture' }
foreach ($case in $cases) {
    $capture = @{
        Configuration=$Configuration; BattleRules=$true; SkipReport=$true
        OnlyPhase='resolving'; RulesOverride=$case.rules; ReplayOverride=$case.replay
        FrameOverride=$case.frame; OutputOverride=(Join-Path $output $case.name)
    }
    if ($OnlyRenderer) { $capture.OnlyRenderer=$OnlyRenderer }
    if ($RuntimeOnly) { $capture.RuntimeOnly=$true }
    & (Join-Path $PSScriptRoot 'Verify-Outskirt-Encounter.ps1') @capture
}
$report = @((Join-Path $PSScriptRoot 'verify_eeveelution_battle.py'), $output)
if ($OnlyCase) { $report += @('--case',$OnlyCase) }
if ($OnlyRenderer) { $report += @('--api',$OnlyRenderer) }
if ($RuntimeOnly) { $report += '--runtime-only' }
& py -3.13 @report
if ($LASTEXITCODE -ne 0) { throw 'Eeveelution native motion verification failed' }
