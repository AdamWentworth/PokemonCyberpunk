[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$projectRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$engineRoot = (Resolve-Path -LiteralPath (Join-Path $projectRoot '../../Phlosion/PhlosionEngine')).Path
$libraryRoot = (Resolve-Path -LiteralPath (Join-Path $projectRoot '../../VFX/VFXLibrary')).Path
$editor = Join-Path $engineRoot 'build-presentation/Debug/PhlosionEditor.exe'
$project = Join-Path $projectRoot 'phlosion.project.json'
$output = Join-Path $projectRoot 'artifacts/confusion-inspector'
foreach ($path in @($editor, $project,
        (Join-Path $projectRoot '.phlosion/editor/Debug/CyberpunkEditorPlugin.dll'),
        (Join-Path $libraryRoot 'effects/colosseum/confusion/attack-3d.vfx.json'),
        (Join-Path $libraryRoot 'effects/colosseum/confusion/damage.vfx.json'))) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing Confusion preview input: $path" }
}
$previous = @{}
foreach ($name in @('PHLOSION_VFX_LIBRARY_ROOT', 'PHLOSION_BACKEND_SCREENSHOT_PATH',
        'PHLOSION_BACKEND_SCREENSHOT_FRAME')) {
    $previous[$name] = [Environment]::GetEnvironmentVariable($name, 'Process')
}
try {
    $env:PHLOSION_VFX_LIBRARY_ROOT = $libraryRoot.Replace('\', '/')
    foreach ($phase in @('attack', 'damage')) {
        $time = if ($phase -eq 'attack') { '0.83' } else { '0.5' }
        foreach ($api in @(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1"))) {
            $run = Join-Path $output "$api-$phase"
            New-Item -ItemType Directory -Path $run -Force | Out-Null
            $png = Join-Path $run 'capture.png'
            $metrics = Join-Path $run 'metrics.json'
            $log = Join-Path $run 'editor.log'
            $env:PHLOSION_BACKEND_SCREENSHOT_PATH = $png.Replace('\', '/')
            $env:PHLOSION_BACKEND_SCREENSHOT_FRAME = '5'
            $started = [DateTime]::UtcNow
            Push-Location $engineRoot
            try {
                $ErrorActionPreference = 'Continue'
                try {
                    & $editor "--project=$project" "--renderer=$api" '--hidden' `
                        '--no-auto-reload' '--frames=7' '--fixed-delta=0.016666667' `
                        "--asset-preview=vfx/confusion-$phase" "--asset-preview-time=$time" `
                        "--state-directory=$(Join-Path $run 'state')" `
                        "--metrics-output=$metrics" *> $log
                    $exitCode = $LASTEXITCODE
                } finally { $ErrorActionPreference = 'Stop' }
            } finally { Pop-Location }
            if ($exitCode -ne 0) { throw "Confusion Inspector $api/$phase exited $exitCode; see $log" }
            foreach ($path in @($png, $metrics)) {
                if (-not (Test-Path -LiteralPath $path -PathType Leaf) -or
                    (Get-Item -LiteralPath $path).LastWriteTimeUtc -lt $started) {
                    throw "Missing or stale Confusion Inspector output: $path"
                }
            }
            Write-Host "CAPTURED Confusion Inspector $api/$phase"
        }
    }
    & py -3.13 (Join-Path $PSScriptRoot 'verify_confusion_inspector.py') $output
    if ($LASTEXITCODE -ne 0) { throw 'Confusion Inspector parity verification failed' }
} finally {
    foreach ($name in $previous.Keys) {
        [Environment]::SetEnvironmentVariable($name, $previous[$name], 'Process')
    }
}
