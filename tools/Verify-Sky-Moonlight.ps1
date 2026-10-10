[CmdletBinding()]
param([string]$OutputRoot='artifacts/sky-weather/moonlight')
$ErrorActionPreference='Stop'
& "$PSScriptRoot/Verify-SkyWeather.ps1" -Calibration -OnlyPreset night -CameraYaw 0 -OutputRoot "$OutputRoot/front"
& "$PSScriptRoot/Verify-SkyWeather.ps1" -Calibration -OnlyPreset night -CameraYaw ([Math]::PI) -OutputRoot "$OutputRoot/back"
$ErrorActionPreference='Continue'
try {
    & py -3.13 "$PSScriptRoot/verify_sky_moonlight.py" $OutputRoot
    $verifyExit=$LASTEXITCODE
} finally {$ErrorActionPreference='Stop'}
if($verifyExit -ne 0){throw 'World moonlight expected-content verification failed'}
