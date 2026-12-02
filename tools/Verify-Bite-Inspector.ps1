[CmdletBinding()]
param(
    [ValidateSet('Debug','RelWithDebInfo','Release')][string]$Configuration = 'RelWithDebInfo',
    [string]$OutputRoot = 'artifacts/bite-inspector',
    [switch]$LegacyEditor
)

$ErrorActionPreference = 'Stop'
$policyReference = @(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1"))[0]
$projectRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$engineRoot = (Resolve-Path -LiteralPath (Join-Path $projectRoot '../../Phlosion/PhlosionEngine')).Path
$libraryRoot = (Resolve-Path -LiteralPath (Join-Path $projectRoot '../../VFX/VFXLibrary')).Path
$editor = if ($LegacyEditor) {
    Join-Path $engineRoot "build-presentation/$Configuration/PhlosionEditor.exe"
} else {
    Join-Path $engineRoot "build/$Configuration/qt-editor/PhlosionQtEditor.exe"
}
[string[]]$hostOptions = if ($LegacyEditor) { '--no-auto-reload' } else { '--viewport-size=272x197' }
$project = Join-Path $projectRoot 'phlosion.project.json'
$output = [IO.Path]::GetFullPath([IO.Path]::Combine($projectRoot, $OutputRoot))
foreach ($path in @($editor, $project,
        (Join-Path $projectRoot ".phlosion/editor/$Configuration/CyberpunkEditorPlugin.dll"),
        (Join-Path $libraryRoot 'effects/colosseum/bite/attack.vfx.json'),
        (Join-Path $libraryRoot 'effects/colosseum/bite/damage.vfx.json'))) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing Bite preview input: $path" }
}
$previous = @{}
foreach ($name in @('PHLOSION_VFX_LIBRARY_ROOT', 'PHLOSION_BACKEND_SCREENSHOT_PATH',
        'PHLOSION_BACKEND_SCREENSHOT_FRAME')) {
    $previous[$name] = [Environment]::GetEnvironmentVariable($name, 'Process')
}
try {
    $env:PHLOSION_VFX_LIBRARY_ROOT = $libraryRoot.Replace('\', '/')
    foreach ($phase in @('attack', 'damage')) {
        $time = if ($phase -eq 'attack') { '0.4' } else { '0.55' }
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
                        @hostOptions '--frames=7' '--fixed-delta=0.016666667' `
                        "--asset-preview=vfx/bite-$phase" "--asset-preview-time=$time" `
                        "--state-directory=$(Join-Path $run 'state')" `
                        "--metrics-output=$metrics" *> $log
                    $exitCode = $LASTEXITCODE
                } finally { $ErrorActionPreference = 'Stop' }
            } finally { Pop-Location }
            if ($exitCode -ne 0) { throw "Bite Inspector $api/$phase exited $exitCode; see $log" }
            foreach ($path in @($png, $metrics)) {
                if (-not (Test-Path -LiteralPath $path -PathType Leaf) -or
                    (Get-Item -LiteralPath $path).LastWriteTimeUtc -lt $started) {
                    throw "Missing or stale Bite Inspector output: $path"
                }
            }
            Write-Host "CAPTURED Bite Inspector $api/$phase"
        }
    }
    $models = @(Get-ChildItem -LiteralPath (Join-Path $projectRoot 'content/phlosion/objects') `
        -Directory -Filter '0196_Espeon_SV-*')
    if ($models.Count -ne 1) { throw 'Expected one cooked Espeon for preview routing check' }
    $modelPath = "content/phlosion/objects/$($models[0].Name)/0196_Espeon_SV.phlo"
    $run = Join-Path $output "$policyReference-model"
    New-Item -ItemType Directory -Path $run -Force | Out-Null
    $modelPng = Join-Path $run 'capture.png'
    $env:PHLOSION_BACKEND_SCREENSHOT_PATH = $modelPng.Replace('\', '/')
    $env:PHLOSION_BACKEND_SCREENSHOT_FRAME = '5'
    $metrics = Join-Path $run 'metrics.json'
    $started = [DateTime]::UtcNow
    Push-Location $engineRoot
    try {
        $ErrorActionPreference = 'Continue'
        try {
            & $editor "--project=$project" "--renderer=$policyReference" '--hidden' `
                @hostOptions '--frames=7' '--fixed-delta=0.016666667' `
                "--asset-preview=$modelPath" '--asset-preview-time=0.7' `
                "--state-directory=$(Join-Path $run 'state')" `
                "--metrics-output=$metrics" *> (Join-Path $run 'editor.log')
            $exitCode = $LASTEXITCODE
        } finally { $ErrorActionPreference = 'Stop' }
    } finally { Pop-Location }
    if ($exitCode -ne 0) {
        throw "Cooked Espeon preview routing failed; see $run/editor.log"
    }
    foreach ($path in @($modelPng, $metrics)) {
        if (-not (Test-Path -LiteralPath $path -PathType Leaf) -or
            (Get-Item -LiteralPath $path).LastWriteTimeUtc -lt $started) {
            throw "Missing or stale cooked Espeon preview output: $path"
        }
    }
    & py -3.13 (Join-Path $PSScriptRoot 'verify_bite_inspector.py') $output
    if ($LASTEXITCODE -ne 0) { throw 'Bite Inspector parity verification failed' }
} finally {
    foreach ($name in $previous.Keys) {
        [Environment]::SetEnvironmentVariable($name, $previous[$name], 'Process')
    }
}
