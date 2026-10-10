[CmdletBinding()]
param(
    [ValidateSet('Debug','RelWithDebInfo','Release')][string]$Configuration='RelWithDebInfo',
    [string]$OutputRoot='artifacts/sky-weather/celestials',
    [ValidateSet('opengl','vulkan','d3d12')][string]$OnlyRenderer='',
    [ValidateSet('runtime','editor')][string]$OnlyHost=''
)
$ErrorActionPreference='Stop'
$options=@{Configuration=$Configuration}
if($OnlyRenderer){$options.OnlyRenderer=$OnlyRenderer}
if($OnlyHost){$options.OnlyHost=$OnlyHost}
# Independently point the existing authoring camera at the configured celestial
# directions. Ordinary gameplay camera policy remains in the scene configuration.
$angle=(17.5-6)/24*2*[Math]::PI
$sunX=[Math]::Cos($angle);$sunY=.75*[Math]::Sin($angle);$sunZ=.35*[Math]::Sin($angle)
$sunPitch=-[Math]::Atan2($sunY,[Math]::Sqrt($sunX*$sunX+$sunZ*$sunZ))
$sunYaw=[Math]::Atan2(-$sunX,-$sunZ)
& "$PSScriptRoot/Verify-SkyWeather.ps1" -SkyOnly -OnlyPreset sunset -CameraPitch $sunPitch -CameraYaw $sunYaw -OutputRoot "$OutputRoot/sun" @options
$moonPitch=-[Math]::Atan2(.75*.55,.35)
& "$PSScriptRoot/Verify-SkyWeather.ps1" -SkyOnly -OnlyPreset night -CameraPitch $moonPitch -CameraYaw ([Math]::PI) -OutputRoot "$OutputRoot/moon" @options
& "$PSScriptRoot/Verify-SkyWeather.ps1" -SkyOnly -OnlyPreset night -CameraPitch -.5 -CameraYaw 0 -OutputRoot "$OutputRoot/stars" @options
if(!$OnlyRenderer -and !$OnlyHost) {
    $ErrorActionPreference='Continue'
    try {
        & py -3.13 "$PSScriptRoot/verify_sky_celestials.py" $OutputRoot
        $verifyExit=$LASTEXITCODE
    } finally {$ErrorActionPreference='Stop'}
    if($verifyExit -ne 0){throw 'Celestial expected-content verification failed'}
}
