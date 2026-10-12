param(
    [string]$EngineRoot = 'D:/UnrealEngine-5.8.0',
    [string]$OutputRoot = (Join-Path $PSScriptRoot '../artifacts/agent-work/rain-quality/reference'),
    [switch]$Inspect,
    [switch]$Motion
)
$ErrorActionPreference = 'Stop'
if ($Inspect -and $Motion) { throw 'Choose inspection or motion capture.' }
$OutputRoot = [IO.Path]::GetFullPath($OutputRoot)
$project = Join-Path $OutputRoot 'unreal-project/WeatherSystem.uproject'
$editor = Join-Path $EngineRoot 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
foreach ($required in @($project, $editor)) {
    if (-not (Test-Path -LiteralPath $required)) {
        throw "Missing reference input: $required. See docs/agent-work/rain-quality/REFERENCE.md."
    }
}
$expectedHash = 'a226a49bda8b63e5564c120487471419da1ad4942dd416db8aa1230cfdb211c2'
$archive = Join-Path $OutputRoot 'WeatherSystem.zip'
if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash.ToLowerInvariant() -ne $expectedHash) {
    throw 'The reference archive does not match the pinned v1 release.'
}
foreach ($script in @('inspect_reference.py', 'capture_reference.py', 'run_capture.py')) {
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot "rain_reference/$script") -Destination (Join-Path $OutputRoot $script)
}
$mode = if ($Inspect) { 'inspection' } elseif ($Motion) { 'motion' } else { 'capture' }
$arguments = @($project, '-unattended', '-nosplash', '-nosound', '-stdout', '-FullStdOutLogOutput',
    "-abslog=$OutputRoot/$mode-replay-engine.log")
if ($Inspect) {
    $arguments += @('-run=pythonscript', "-script=$OutputRoot/inspect_reference.py", '-nullrhi')
} else {
    $arguments += @("-ExecutePythonScript=$OutputRoot/run_capture.py", '-d3d11', '-RenderOffscreen')
}
$priorMotion = $env:PHLOSION_RAIN_REFERENCE_MOTION
try {
    $env:PHLOSION_RAIN_REFERENCE_MOTION = if ($Motion) { '1' } else { '0' }
    $started = [DateTime]::UtcNow
    $consoleLog = Join-Path $OutputRoot "$mode-replay-console.log"
    & $editor @arguments *> $consoleLog
    if ($LASTEXITCODE -ne 0) { throw "Unreal $mode failed with exit code $LASTEXITCODE; see $OutputRoot/$mode-replay-console.log." }
    $marker = if ($Inspect) { 'RAIN_REFERENCE_INSPECTION_COMPLETE' } else { 'RAIN_REFERENCE_CAPTURE_COMPLETE' }
    if (-not (Select-String -LiteralPath $consoleLog -SimpleMatch $marker -Quiet)) {
        throw "Unreal did not finish $mode; see $consoleLog."
    }
    $report = Join-Path $OutputRoot $(if ($Inspect) { 'asset-inspection.json' } elseif ($Motion) { 'motion-report.json' } else { 'capture-report.json' })
    if (-not (Test-Path -LiteralPath $report) -or (Get-Item -LiteralPath $report).LastWriteTimeUtc -lt $started) {
        throw "Unreal did not produce a fresh report: $report."
    }
    if (-not $Inspect) {
        $data = Get-Content -LiteralPath $report -Raw | ConvertFrom-Json
        $expectedFrames = if ($Motion) { 360 } else { 112 }
        if ($data.frames.Count -ne $expectedFrames) { throw "Expected $expectedFrames captures in $report." }
        $captureDir = if ($Motion) { 'motion-captures' } else { 'captures' }
        foreach ($frame in $data.frames) {
            if (-not (Test-Path -LiteralPath (Join-Path $OutputRoot "$captureDir/$($frame.file)"))) {
                throw "Missing capture: $($frame.file)"
            }
        }
    }
    Write-Output "Unreal rain reference $mode complete: $OutputRoot"
} finally {
    if ($null -eq $priorMotion) { Remove-Item Env:/PHLOSION_RAIN_REFERENCE_MOTION -ErrorAction SilentlyContinue }
    else { $env:PHLOSION_RAIN_REFERENCE_MOTION = $priorMotion }
}
