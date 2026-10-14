[CmdletBinding()]
param(
    [string]$OutputRoot = 'artifacts/agent-work/outskirt-blockout/matrix',
    [ValidateSet('opengl','vulkan','d3d12')][string]$OnlyRenderer = '',
    [ValidateSet('runtime','editor')][string]$OnlyHost = ''
)
$ErrorActionPreference = 'Stop'
$projectRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$OutputRoot = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
$capture = Join-Path $PSScriptRoot 'Verify-SkyWeather.ps1'
$common = @{ OutskirtBlockout=$true; CameraPitch=.18 }
if ($OnlyRenderer) { $common.OnlyRenderer=$OnlyRenderer }
if ($OnlyHost) { $common.OnlyHost=$OnlyHost }
# Complementary aspects cover both camera framings in each host/API and mode.
foreach ($mode in @('field','battle')) {
    $battle = $mode -eq 'battle'
    $dayAspect = if ($battle) { '21x9' } else { '16x9' }
    $nightAspect = if ($battle) { '16x9' } else { '21x9' }
    & $capture @common -Battle:$battle -OnlyPreset noon -OnlyAspect $dayAspect -OutputRoot (Join-Path $OutputRoot "day-$mode")
    & $capture @common -Battle:$battle -OnlyPreset night -OnlyAspect $nightAspect -OutputRoot (Join-Path $OutputRoot "night-$mode")
    & $capture @common -Battle:$battle -OnlyPreset night -OnlyAspect $dayAspect -WeatherPreset overcast -RainPreset heavy `
        -WetnessReviewSeconds 45 -CaptureFrame 150 -OutputRoot (Join-Path $OutputRoot "rain-$mode")
}
& py -3.13 (Join-Path $PSScriptRoot 'verify_outskirt_blockout.py') $OutputRoot (Join-Path $projectRoot '.phlosion/outskirt-blockout/v1/manifest.json')
if ($LASTEXITCODE -ne 0) { throw 'Blockout content oracle failed' }
