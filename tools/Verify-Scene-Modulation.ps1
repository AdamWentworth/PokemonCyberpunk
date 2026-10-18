[CmdletBinding()]
param(
    [ValidateSet('Debug','RelWithDebInfo')][string]$Configuration = 'RelWithDebInfo',
    [ValidateSet('','peak','ramp','handoff','recovery','release','miss','reset')][string]$OnlyCase = '',
    [switch]$UsePreparedFixtures
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$output = Join-Path $root 'artifacts/scene-modulation'
if (-not $UsePreparedFixtures) {
    & py -3.13 (Join-Path $PSScriptRoot 'scene_modulation_fixtures.py') $root $output
    if ($LASTEXITCODE -ne 0) { throw 'Could not prepare environment fixtures' }
}
$cases = Get-Content (Join-Path $output 'cases.json') -Raw | ConvertFrom-Json
if ($OnlyCase) { $cases = @($cases | Where-Object label -eq $OnlyCase) }
foreach ($case in $cases) {
    $arguments = @{
        Configuration=$Configuration; BattleRules=$true; SkipReport=$true
        OnlyPhase='resolving'; OnlyAspect='16x9'; SceneOverride=$case.scene
        RulesOverride=$case.rules; ReplayOverride=$case.replay; FrameOverride=$case.frame
        OutputOverride=(Join-Path $output $case.name)
    }
    # Peak/off qualifies all APIs; phase boundaries and reset cover both hosts on GL.
    if ($case.label -ne 'peak') { $arguments.OnlyRenderer = (@(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1")))[0] }
    # Reset rewinds the battle tick; the normal capture fast-forward threshold
    # would otherwise suppress world draws after R.
    if ($case.label -eq 'reset') { $arguments.NoFastForward = $true }
    & (Join-Path $PSScriptRoot 'Verify-Outskirt-Encounter.ps1') @arguments
}
$reportArgs = @($output)
if ($OnlyCase) { $reportArgs += @('--case', $OnlyCase) }
& py -3.13 (Join-Path $PSScriptRoot 'verify_scene_modulation.py') @reportArgs
if ($LASTEXITCODE -ne 0) { throw 'Scene modulation content/state contracts failed' }
