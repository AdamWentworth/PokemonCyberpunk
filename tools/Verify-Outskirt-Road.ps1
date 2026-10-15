[CmdletBinding()]
param(
    [ValidateSet('views','movement')][string]$Stage='views',
    [ValidateSet('','opengl','vulkan','d3d12')][string]$OnlyRenderer='',
    [ValidateSet('','runtime','editor')][string]$OnlyHost='',
    [string]$OutputRoot='artifacts/road-v1/final'
)
$ErrorActionPreference='Stop'
$project=Split-Path $PSScriptRoot -Parent
$OutputRoot=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
New-Item -ItemType Directory -Force -Path $OutputRoot | Out-Null
$saved=[Environment]::GetEnvironmentVariable('PHLOSION_FOLIAGE_TIME','Process')
try {
    $env:PHLOSION_FOLIAGE_TIME='6'
    $common=@{OutskirtStation=$true;OnlyAspect='16x9';OnlyPreset='noon';WeatherPreset='clear';DisableRain=$true;CameraPitch=.18;CaptureFrame=24}
    if($OnlyRenderer){$common.OnlyRenderer=$OnlyRenderer}
    if($OnlyHost){$common.OnlyHost=$OnlyHost}
    if($Stage -eq 'views') {
        foreach($view in @('day','rain-night','battle')) {
            $options=$common.Clone()
            if($view -eq 'rain-night') {
                $options.OnlyPreset='night';$options.WeatherPreset='overcast';$options.DisableRain=$false
                $options.RainStyle='hybrid-experiment';$options.RainPreset='heavy'
                $options.NightLightsPreview=$true;$options.WetnessReviewSeconds=45;$options.CaptureFrame=150
            }
            if($view -eq 'battle'){$options.Battle=$true;$options.CaptureFrame=120}
            & (Join-Path $PSScriptRoot 'Verify-SkyWeather.ps1') @options -OutputRoot (Join-Path $OutputRoot $view)
            if($LASTEXITCODE -ne 0){throw "Road $view capture failed"}
        }
    } else {
        $scene=Get-Content (Join-Path $project '.phlosion/outskirt-station/v1/encounter.json') -Raw | ConvertFrom-Json
        $scene.wes_spawn=@(-5,.9,-3)
        $scenePath=Join-Path $OutputRoot 'crossing-encounter.json'
        $scene | ConvertTo-Json -Depth 30 | Set-Content $scenePath -Encoding UTF8
        $replay=Join-Path $OutputRoot 'crossing-replay.json'
        '{"schema":"phlosion-sdl-replay-v1","events":[{"frame":5,"type":"key","key":"W","down":true},{"frame":485,"type":"key","key":"W","down":false}]}' | Set-Content $replay -Encoding UTF8
        $common.CaptureFrame=500
        & (Join-Path $PSScriptRoot 'Verify-SkyWeather.ps1') @common -BlockoutEncounter $scenePath -ReplayPath $replay -OutputRoot (Join-Path $OutputRoot 'crossing')
        if($LASTEXITCODE -ne 0){throw 'Road crossing capture failed'}
    }
} finally {[Environment]::SetEnvironmentVariable('PHLOSION_FOLIAGE_TIME',$saved,'Process')}
