[CmdletBinding()]
param(
    [ValidateSet('views','oracle','distance','performance','rain')][string]$Stage='views',
    [ValidateSet('','vulkan','d3d12')][string]$OnlyRenderer='',
    [ValidateSet('','runtime','editor')][string]$OnlyHost='',
    [ValidateRange(240,3000)][int]$PerformanceFrames=1000,
    [string]$OutputRoot
)
$ErrorActionPreference='Stop'
$project=Split-Path $PSScriptRoot -Parent
if(!$OutputRoot){$OutputRoot=Join-Path $project 'artifacts/vegetation-v1'}
$OutputRoot=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
New-Item -ItemType Directory -Force -Path $OutputRoot | Out-Null
$names=@('PHLOSION_FOLIAGE_SINGLE','PHLOSION_FOLIAGE_PILOT','PHLOSION_FOLIAGE_CPU_REFERENCE','PHLOSION_FOLIAGE_REFERENCE','PHLOSION_FOLIAGE_TIME','PHLOSION_DISABLE_FOLIAGE','PHLOSION_FOLIAGE_STRENGTH')
$saved=@{};foreach($n in $names){$saved[$n]=[Environment]::GetEnvironmentVariable($n,'Process')}
try {
    foreach($n in $names){[Environment]::SetEnvironmentVariable($n,$null,'Process')}
    $common=@{OutskirtStation=$true;OnlyAspect='16x9';OnlyPreset='noon';WeatherPreset='clear';DisableRain=$true;CaptureFrame=24}
    if($OnlyRenderer){$common.OnlyRenderer=$OnlyRenderer};if($OnlyHost){$common.OnlyHost=$OnlyHost}
    $env:PHLOSION_FOLIAGE_TIME='6'
    if($Stage -eq 'views') {
        foreach($view in @('default','night','battle')) {
            $args=@{};foreach($k in $common.Keys){$args[$k]=$common[$k]}
            if($view -eq 'night'){$args.OnlyPreset='night';$args.NightLightsPreview=$true}
            if($view -eq 'battle'){$args.Battle=$true;$args.CaptureFrame=120}
            & (Join-Path $PSScriptRoot 'Verify-SkyWeather.ps1') @args -OutputRoot (Join-Path $OutputRoot $view)
        }
    } elseif($Stage -in @('oracle','distance')) {
        $scene=Get-Content (Join-Path $project '.phlosion/outskirt-station/v1/encounter.json') -Raw | ConvertFrom-Json
        $scene.wes_spawn=@(13.5,.9,-19);$scene.camera.pivot_offset=@(-2.5,-.3,-3)
        $env:PHLOSION_FOLIAGE_SINGLE='1';$env:PHLOSION_FOLIAGE_REFERENCE='1';$env:PHLOSION_FOLIAGE_STRENGTH='.7'
        $common.CameraPitch=.16
        if($Stage -eq 'oracle') {
            $scene.camera.distance=6;$path=Join-Path $OutputRoot 'oracle-encounter.json'
            $scene | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath $path -Encoding UTF8
            foreach($method in @('gpu','cpu')) {foreach($time in @(0,6)) {
                $env:PHLOSION_FOLIAGE_CPU_REFERENCE=if($method -eq 'cpu'){'1'}else{'0'};$env:PHLOSION_FOLIAGE_TIME="$time"
                $args=@{};foreach($k in $common.Keys){$args[$k]=$common[$k]}
                if($method -eq 'cpu' -and !$OnlyHost){$args.OnlyHost='runtime'}
                & (Join-Path $PSScriptRoot 'Verify-SkyWeather.ps1') @args -BlockoutEncounter $path -OutputRoot (Join-Path $OutputRoot "$method-$time")
            }}
        } else {
            foreach($distance in @(19,23,27,48,56,70)) {
                # Move the pivot along the view ray instead of exceeding the
                # gameplay camera's 30 m distance clamp.
                $delta=$distance-6;$scene.camera.distance=6
                $scene.camera.pivot_offset=@(-2.5,(-.3+$delta*[Math]::Sin(.16)),(-3+$delta*[Math]::Cos(.16)))
                $path=Join-Path $OutputRoot "distance-$distance.json"
                $scene | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath $path -Encoding UTF8
                & (Join-Path $PSScriptRoot 'Verify-SkyWeather.ps1') @common -BlockoutEncounter $path -OutputRoot (Join-Path $OutputRoot "distance-$distance")
                if($distance -in @(23,70)) {
                    $env:PHLOSION_DISABLE_FOLIAGE='1'
                    & (Join-Path $PSScriptRoot 'Verify-SkyWeather.ps1') @common -BlockoutEncounter $path -OutputRoot (Join-Path $OutputRoot "distance-$distance-off")
                    $env:PHLOSION_DISABLE_FOLIAGE='0'
                }
            }
        }
    } elseif($Stage -eq 'performance') {
        $common.OnlyHost='runtime';$common.Performance=$true;$common.CaptureFrame=$PerformanceFrames
        $scene=Get-Content (Join-Path $project '.phlosion/outskirt-station/v1/encounter.json') -Raw | ConvertFrom-Json
        $scene.wes_spawn=@(13.5,.9,-19);$scene.camera.pivot_offset=@(-2.5,-.3,-3);$scene.camera.distance=6
        $path=Join-Path $OutputRoot 'performance-encounter.json'
        $scene | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath $path -Encoding UTF8
        $common.BlockoutEncounter=$path;$common.CameraPitch=.16
        $apis=if($OnlyRenderer){@($OnlyRenderer)}else{@(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1"))}
        foreach($api in $apis){foreach($setting in @('off','on')) {
            $common.OnlyRenderer=$api
            $env:PHLOSION_DISABLE_FOLIAGE=if($setting -eq 'off'){'1'}else{'0'}
            if(Get-Command nvidia-smi -ErrorAction SilentlyContinue) {
                & nvidia-smi --query-gpu=clocks.gr,clocks.mem,temperature.gpu,utilization.gpu,utilization.decoder --format=csv | Set-Content (Join-Path $OutputRoot "performance-$setting-$api-gpu.csv")
            }
            & (Join-Path $PSScriptRoot 'Verify-SkyWeather.ps1') @common -OutputRoot (Join-Path $OutputRoot "performance-$setting")
        }}
    } else {
        $common.DisableRain=$false;$common.WeatherPreset='overcast';$common.RainPreset='heavy';$common.CaptureFrame=120
        foreach($style in @('current','cp2077-v4','hybrid-experiment')) {
            & (Join-Path $PSScriptRoot 'Verify-SkyWeather.ps1') @common -RainStyle $style -OutputRoot (Join-Path $OutputRoot "rain-$style")
        }
    }
} finally {foreach($n in $names){[Environment]::SetEnvironmentVariable($n,$saved[$n],'Process')}}
