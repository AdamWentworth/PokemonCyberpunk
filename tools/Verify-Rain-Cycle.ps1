[CmdletBinding()]
param(
    [string]$OutputRoot='artifacts/agent-work/rain-quality/r5-cycle',
    [ValidateSet('','opengl','vulkan','d3d12')][string]$OnlyRenderer=''
)
$ErrorActionPreference='Stop'
$projectRoot=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
Set-Location $projectRoot
$root=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
$rendererOptions=@{}
if($OnlyRenderer){$rendererOptions.OnlyRenderer=$OnlyRenderer}
# CPU/PCM tests cover the actual 180-second period; this short native cycle
# exercises every phase plus battle, return, focus and pause with every draw.
& "$PSScriptRoot/Verify-SkyWeather.ps1" @rendererOptions -OnlyAspect 16x9 -OnlyPreset cycle `
    -WeatherPreset cycle -WeatherCycleSeconds 6 -RainPreset cycle -CaptureFrame 540 `
    -ReplayPath tests/rain_audio_clock_replay.json -OutputRoot "$root/clock"
if($OnlyRenderer){return}
$ErrorActionPreference='Continue'
try {
    & py -3.13 "$PSScriptRoot/verify_rain_cycle.py" "$root/clock"
    if($LASTEXITCODE -ne 0){throw 'Native rain cycle checks failed'}
    & ./build/RelWithDebInfo/CyberpunkRainPresetsTests.exe --cycle-audio-review "$root/audio" *> "$root/audio-review.log"
    if($LASTEXITCODE -ne 0){throw 'Rain cycle audio render failed'}
    & py -3.13 "$PSScriptRoot/verify_rain_cycle.py" "$root/audio" --audio
    if($LASTEXITCODE -ne 0){throw 'Rain cycle PCM checks failed'}
} finally { $ErrorActionPreference='Stop' }
