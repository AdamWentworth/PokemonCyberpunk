[CmdletBinding()]
param([string]$OutputRoot='artifacts/agent-work/rain-quality/r3/contacts')
$ErrorActionPreference='Stop'
foreach ($frame in @(126,140,180)) {
    & "$PSScriptRoot/Verify-SkyWeather.ps1" -OnlyAspect 16x9 -OnlyPreset noon `
        -WeatherPreset overcast -RainPreset heavy -WetnessReviewSeconds 45 `
        -CaptureFrame $frame -ReplayPath "$PSScriptRoot/../tests/rain_contacts_replay.json" `
        -OutputRoot "$OutputRoot/frame-$frame"
}
& py -3.13 "$PSScriptRoot/verify_rain_contacts.py" $OutputRoot
if ($LASTEXITCODE -ne 0) { throw 'Rain contact motion/pause qualification failed' }
