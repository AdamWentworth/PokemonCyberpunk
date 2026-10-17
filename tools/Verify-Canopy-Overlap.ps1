[CmdletBinding()]
param([string]$OutputRoot='artifacts/lighting-foundation/emission/overlap')
$ErrorActionPreference='Stop'
$project=Split-Path $PSScriptRoot
$root=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
New-Item -ItemType Directory -Force -Path $root | Out-Null
$source=Get-Content -LiteralPath "$project/.phlosion/outskirt-station/v1/profile.json" -Raw
$scene=Get-Content -LiteralPath "$project/.phlosion/outskirt-station/v1/encounter.json" -Raw | ConvertFrom-Json
$scene.PSObject.Properties.Remove('layout')
$scene.wes_spawn=@(-18,.9,-22)
$scene | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath "$root/view.json"
foreach($mode in @('off','pink','blue','both')) {
    $profile=$source | ConvertFrom-Json
    foreach($light in $profile.lights) {$light.intensity=@(0,0,0)}
    foreach($fixture in $profile.fixtures) {
        $active=$fixture.id.StartsWith('canopy-') -and ($mode -eq 'both' -or $fixture.id.StartsWith("canopy-$mode-"))
        if(!$active) {$fixture.condition='dead'}
    }
    $path=Join-Path $root "profile-$mode.json"
    $profile | ConvertTo-Json -Depth 30 | Set-Content -LiteralPath $path
    & "$PSScriptRoot/Verify-SkyWeather.ps1" -OutskirtStation -StationEncounter "$root/view.json" `
        -OutdoorProfilePath $path -OnlyAspect 16x9 -OnlyRenderer d3d12 -OnlyHost runtime `
        -OnlyPreset night -WeatherPreset clear -DisableRain -DisablePuddles -DisableBloom `
        -CameraPitch .10 -CameraYaw .35 -OutputRoot "$root/$mode"
    if($LASTEXITCODE -ne 0) {throw "Overlap capture $mode failed"}
}
