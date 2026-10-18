[CmdletBinding()]
param([string]$OutputRoot = 'artifacts/agent-work/outskirt-blockout/performance')
$ErrorActionPreference = 'Stop'
$OutputRoot = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
foreach ($api in @(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1"))) {
    foreach ($variant in @('original','blockout')) {
        & (Join-Path $PSScriptRoot 'Verify-SkyWeather.ps1') -OutskirtBlockout:($variant -eq 'blockout') `
            -OnlyRenderer $api -OnlyHost runtime -OnlyAspect 16x9 -OnlyPreset noon -Performance `
            -WeatherPreset overcast -RainPreset heavy -WetnessReviewSeconds 45 -CameraPitch .18 `
            -OutputRoot (Join-Path $OutputRoot $variant)
    }
}
& py -3.13 (Join-Path $PSScriptRoot 'measure_outskirt_blockout.py') $OutputRoot
if ($LASTEXITCODE -ne 0) { throw 'Blockout timing report failed' }
