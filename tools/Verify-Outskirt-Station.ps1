[CmdletBinding()]
param(
    [string]$OutputRoot = 'artifacts/agent-work/outskirt-station/matrix',
    [ValidateSet('opengl','vulkan','d3d12')][string]$OnlyRenderer = '',
    [ValidateSet('runtime','editor')][string]$OnlyHost = ''
)
$ErrorActionPreference = 'Stop'
$projectRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$OutputRoot = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
$common = @{OutskirtStation=$true; CameraPitch=.18}
if ($OnlyRenderer) { $common.OnlyRenderer=$OnlyRenderer }
if ($OnlyHost) { $common.OnlyHost=$OnlyHost }
foreach ($mode in @('field','battle')) {
    $battle = $mode -eq 'battle'
    foreach ($preset in @('noon','night')) {
        $label = if ($preset -eq 'noon') { 'day' } else { 'night' }
        & (Join-Path $PSScriptRoot 'Verify-SkyWeather.ps1') @common -Battle:$battle -OnlyPreset $preset -OnlyAspect 16x9 -OutputRoot (Join-Path $OutputRoot "$label-$mode")
    }
    & (Join-Path $PSScriptRoot 'Verify-SkyWeather.ps1') @common -Battle:$battle -OnlyPreset night -OnlyAspect 16x9 -WeatherPreset overcast -RainPreset heavy -WetnessReviewSeconds 45 -CaptureFrame 150 -OutputRoot (Join-Path $OutputRoot "rain-$mode")
}
& (Join-Path $PSScriptRoot 'Verify-SkyWeather.ps1') @common -OnlyPreset sunset -OnlyAspect 16x9 -OutputRoot (Join-Path $OutputRoot 'sunset-field')
$oracleOptions = @()
if ($OnlyRenderer) { $oracleOptions += @('--only-renderer',$OnlyRenderer) }
if ($OnlyHost) { $oracleOptions += @('--only-host',$OnlyHost) }
& py -3.13 (Join-Path $PSScriptRoot 'verify_outskirt_station.py') $OutputRoot (Join-Path $projectRoot '.phlosion/outskirt-station/v1') @oracleOptions
if ($LASTEXITCODE -ne 0) { throw 'Detailed station content oracle failed' }
