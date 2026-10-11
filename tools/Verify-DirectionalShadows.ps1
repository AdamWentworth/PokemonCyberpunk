[CmdletBinding()]
param([string]$OutputRoot='artifacts/sky-weather/directional-shadows')
$ErrorActionPreference='Stop'
$capture=Join-Path $PSScriptRoot 'Verify-SkyWeather.ps1'
foreach ($preset in @('noon','dawn','sunset','night')) {
    & $capture -OnlyPreset $preset -OutputRoot "$OutputRoot/field"
    & $capture -OnlyPreset $preset -DisableDirectionalShadows -OutputRoot "$OutputRoot/field-off"
    & $capture -Battle -OnlyPreset $preset -OutputRoot "$OutputRoot/battle"
    & $capture -Battle -OnlyPreset $preset -DisableDirectionalShadows -OutputRoot "$OutputRoot/battle-off"
}
foreach ($preset in @('noon','night')) {
    & $capture -Calibration -OnlyPreset $preset -CameraPitch .60 -CameraYaw 3.141592653589793 -OutputRoot "$OutputRoot/neutral"
    & $capture -Calibration -OnlyPreset $preset -CameraPitch .60 -CameraYaw 3.141592653589793 -DisableDirectionalShadows -OutputRoot "$OutputRoot/neutral-off"
}
foreach ($variant in @('opaque','caster-off','receiver-off','masked','skinned','blend','unlit')) {
    & $capture -Calibration -ShadowCalibration $variant -OnlyPreset noon -OnlyAspect 16x9 `
        -CameraPitch .60 -CameraYaw 3.141592653589793 -OutputRoot "$OutputRoot/policy-$variant"
}
& $capture -Calibration -ShadowCalibration opaque -OnlyPreset noon -OnlyAspect 16x9 `
    -CameraPitch .60 -CameraYaw 3.141592653589793 -DisableDirectionalShadows -OutputRoot "$OutputRoot/policy-off"
foreach ($preset in @('noon','night')) {
    & $capture -SkyOnly -OnlyPreset $preset -OutputRoot "$OutputRoot/sky"
    & $capture -SkyOnly -OnlyPreset $preset -DisableDirectionalShadows -OutputRoot "$OutputRoot/sky-off"
}
$ErrorActionPreference='Continue'
& py -3.13 "$PSScriptRoot/verify_directional_shadows.py" $OutputRoot
$verifyExit=$LASTEXITCODE
$ErrorActionPreference='Stop'
if ($verifyExit -ne 0) {throw 'Directional-shadow expected-content verification failed'}
