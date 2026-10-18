[CmdletBinding()]
param([string]$OutputRoot = 'artifacts/agent-work/outskirt-station/performance')
$ErrorActionPreference = 'Stop'
$OutputRoot = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
foreach ($api in @(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1"))) {
    foreach ($variant in @('blockout','station')) {
        & (Join-Path $PSScriptRoot 'Verify-SkyWeather.ps1') -OutskirtBlockout:($variant -eq 'blockout') -OutskirtStation:($variant -eq 'station') `
            -OnlyRenderer $api -OnlyHost runtime -OnlyAspect 16x9 -OnlyPreset noon -Performance `
            -WeatherPreset overcast -RainPreset heavy -WetnessReviewSeconds 45 -CameraPitch .18 `
            -OutputRoot (Join-Path $OutputRoot $variant)
    }
}
& py -3.13 (Join-Path $PSScriptRoot 'measure_outskirt_blockout.py') $OutputRoot --baseline blockout --candidate station
if ($LASTEXITCODE -ne 0) { throw 'Detailed station timing report failed' }
