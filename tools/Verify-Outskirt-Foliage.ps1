[CmdletBinding()]
param(
    [ValidateSet('close','shadow','battle','default','distance')][string]$Stage='close',
    [ValidateSet('','opengl','vulkan','d3d12')][string]$OnlyRenderer='',
    [ValidateSet('','runtime','editor')][string]$OnlyHost='',
    [string]$OutputRoot,
    [string]$RuntimeExecutable='',
    [string]$EditorProjectFile=''
)
$ErrorActionPreference='Stop'
$project=Split-Path $PSScriptRoot -Parent
if (!$OutputRoot) { $OutputRoot=Join-Path $project 'artifacts/foliage-runtime-v2' }
$OutputRoot=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
New-Item -ItemType Directory -Force -Path $OutputRoot | Out-Null
$names=@('PHLOSION_FOLIAGE_TIME','PHLOSION_FOLIAGE_STRENGTH','PHLOSION_FOLIAGE_REFERENCE','PHLOSION_DISABLE_FOLIAGE','PHLOSION_FOLIAGE_PILOT')
$previous=@{};foreach($name in $names){$previous[$name]=[Environment]::GetEnvironmentVariable($name,'Process')}
try {
    foreach($name in $names){[Environment]::SetEnvironmentVariable($name,$null,'Process')}
    # Preserve the original CPU pilot as an independent regression control.
    # The populated GPU scene has its own Verify-DesertVegetation matrix.
    $env:PHLOSION_FOLIAGE_PILOT='1'
    $common=@{OnlyPreset='noon';OnlyAspect='16x9';OutskirtStation=$true;DisableRain=$true;WeatherPreset='clear';CameraPitch=.16}
    if($OnlyRenderer){$common.OnlyRenderer=$OnlyRenderer};if($OnlyHost){$common.OnlyHost=$OnlyHost}
    if($RuntimeExecutable){$common.RuntimeExecutable=$RuntimeExecutable};if($EditorProjectFile){$common.EditorProjectFile=$EditorProjectFile}
    if($Stage -eq 'distance') {
        $scene=Get-Content -LiteralPath (Join-Path $project '.phlosion/outskirt-station/v1/encounter.json') -Raw | ConvertFrom-Json
        $plant=Get-Content -LiteralPath (Join-Path $project '.phlosion/outskirt-station/v1/foliage/manifest.json') -Raw | ConvertFrom-Json
        $scene.wes_spawn=@(($plant.placement[0]+2.5),.9,($plant.placement[2]+3))
        $scene.camera.pivot_offset=@(-2.5,-.3,-3)
        $env:PHLOSION_FOLIAGE_TIME='0';$env:PHLOSION_FOLIAGE_STRENGTH='0.7';$env:PHLOSION_FOLIAGE_REFERENCE='1'
        foreach($distance in @(6,25)) {
            $scene.camera.distance=$distance
            $scenePath=Join-Path $OutputRoot "distance-$distance.json"
            $scene | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath $scenePath -Encoding UTF8
            $common.BlockoutEncounter=$scenePath
            & (Join-Path $PSScriptRoot 'Verify-SkyWeather.ps1') @common -CaptureFrame 24 -OutputRoot (Join-Path $OutputRoot "after-$distance")
        }
    } elseif($Stage -in @('close','shadow')) {
        $scene=Get-Content -LiteralPath (Join-Path $project '.phlosion/outskirt-station/v1/encounter.json') -Raw | ConvertFrom-Json
        $plant=Get-Content -LiteralPath (Join-Path $project '.phlosion/outskirt-station/v1/foliage/manifest.json') -Raw | ConvertFrom-Json
        $scene.wes_spawn=@(($plant.placement[0]+2.5),.9,($plant.placement[2]+3))
        $scene.camera.pivot_offset=@(-2.5,-.3,-3);$scene.camera.distance=6
        $scenePath=Join-Path $OutputRoot 'close-encounter.json'
        $scene | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath $scenePath -Encoding UTF8
        $common.BlockoutEncounter=$scenePath
        $env:PHLOSION_FOLIAGE_STRENGTH='0.7';$env:PHLOSION_FOLIAGE_REFERENCE='1'
        $samples=if($Stage -eq 'shadow'){@('shadow-0','shadow-6')}else{@('time-0','time-6','off')}
        if($Stage -eq 'shadow'){$common.WorldHour=8}
        foreach($sample in $samples) {
            $env:PHLOSION_FOLIAGE_TIME=if($sample.EndsWith('-6')){'6'}else{'0'}
            $env:PHLOSION_DISABLE_FOLIAGE=if($sample -eq 'off'){'1'}else{'0'}
            & (Join-Path $PSScriptRoot 'Verify-SkyWeather.ps1') @common -CaptureFrame 24 -OutputRoot (Join-Path $OutputRoot $sample)
        }
    } else {
        if($Stage -eq 'battle'){$common.Battle=$true;$common.CaptureFrame=120}else{$common.CaptureFrame=24}
        & (Join-Path $PSScriptRoot 'Verify-SkyWeather.ps1') @common -OutputRoot (Join-Path $OutputRoot $Stage)
    }
} finally {foreach($name in $names){[Environment]::SetEnvironmentVariable($name,$previous[$name],'Process')}}
