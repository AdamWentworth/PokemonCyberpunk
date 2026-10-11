[CmdletBinding()]
param([string]$OutputRoot='artifacts/sky-weather/night-lights',[switch]$DisableDirectionalShadows)
$ErrorActionPreference='Stop'
$capture=Join-Path $PSScriptRoot 'Verify-SkyWeather.ps1'
& $capture -NightLightsPreview -DisableDirectionalShadows:$DisableDirectionalShadows -OutputRoot "$OutputRoot/field"
& $capture -NightLightsPreview -DisableDirectionalShadows:$DisableDirectionalShadows -Battle -OutputRoot "$OutputRoot/battle"
& $capture -NightLightsPreview -DisableDirectionalShadows:$DisableDirectionalShadows -OnlyPreset night -DisableNightLights -OutputRoot "$OutputRoot/field-off"
& $capture -NightLightsPreview -DisableDirectionalShadows:$DisableDirectionalShadows -Battle -OnlyPreset night -DisableNightLights -OutputRoot "$OutputRoot/battle-off"
& $capture -NightLightsPreview -DisableDirectionalShadows:$DisableDirectionalShadows -Calibration -NightLightCalibration -OnlyPreset night -CameraPitch .60 -OutputRoot "$OutputRoot/neutral"
& $capture -NightLightsPreview -DisableDirectionalShadows:$DisableDirectionalShadows -Calibration -NightLightCalibration -OnlyPreset night -CameraPitch .60 -DisableNightLights -OutputRoot "$OutputRoot/neutral-off"
$ErrorActionPreference='Continue'
try {
    & py -3.13 "$PSScriptRoot/verify_night_lights.py" $OutputRoot
    $verifyExit=$LASTEXITCODE
} finally {$ErrorActionPreference='Stop'}
if($verifyExit -ne 0){throw 'Night-light expected-content verification failed'}
