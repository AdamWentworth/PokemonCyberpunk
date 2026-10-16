[CmdletBinding()]
param(
    [ValidateSet('calibration','station','performance')][string]$Stage='calibration',
    [string]$OutputRoot='artifacts/rect-lights',
    [ValidateSet('opengl','vulkan','d3d12')][string]$OnlyRenderer='',
    [ValidateSet('runtime','editor')][string]$OnlyHost=''
)
$ErrorActionPreference='Stop'
$root=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
$project=Split-Path $PSScriptRoot
New-Item -ItemType Directory $root -Force | Out-Null
$options=@{OnlyAspect='16x9';RainStyle='hybrid-experiment'}
if($OnlyRenderer) {$options.OnlyRenderer=$OnlyRenderer}
if($OnlyHost) {$options.OnlyHost=$OnlyHost}
if($Stage -eq 'calibration') {
    foreach($mode in @('diffuse','specular','rotated','back','off')) {
        & "$PSScriptRoot/Verify-SkyWeather.ps1" @options -Calibration -OnlyPreset noon `
            -RectLightCalibration $mode -CameraPitch .6 -OutputRoot "$root/$mode"
    }
} else {
    $scene=Get-Content "$project/.phlosion/outskirt-station/v1/encounter.json" -Raw | ConvertFrom-Json
    $scene.PSObject.Properties.Remove('layout');$scene.wes_spawn=@(-16,.9,-14)
    $scene | ConvertTo-Json -Depth 20 | Set-Content "$root/lamp-encounter.json"
    $profile=Get-Content "$project/.phlosion/outskirt-station/v1/profile.json" -Raw | ConvertFrom-Json
    # A controlled comparison retains the preceding canopy point-source setup.
    $profile.lights[0].intensity=@(24,2,9);$profile.lights[1].intensity=@(3,11,34)
    foreach($fixture in $profile.fixtures) {$fixture.PSObject.Properties.Remove('rectangle')}
    $profile | ConvertTo-Json -Depth 20 | Set-Content "$root/old-point-profile.json"
    foreach($mode in @('area','old-point')) {
        $extra=@{}
        if($mode -eq 'old-point') {$extra.OutdoorProfilePath="$root/old-point-profile.json"}
        if($Stage -eq 'performance') {$extra.Performance=$true;$options.OnlyHost='runtime'}
        & "$PSScriptRoot/Verify-SkyWeather.ps1" @options @extra -OutskirtStation -OnlyPreset night `
            -StationEncounter "$root/lamp-encounter.json" -CameraPitch .32 -OutputRoot "$root/$Stage-$mode"
    }
}
