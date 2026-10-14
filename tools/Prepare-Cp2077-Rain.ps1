[CmdletBinding()]
param(
    [string]$ResearchRoot = 'D:/Projects/Research/CyberpunkRainResearch',
    [string]$OutputRoot,
    [switch]$VerifyOnly
)
$ErrorActionPreference = 'Stop'
if (!$OutputRoot) {
    $OutputRoot = if ($env:PHLOSION_CP2077_RAIN_ROOT) { $env:PHLOSION_CP2077_RAIN_ROOT } else {
        Join-Path $PSScriptRoot '../.phlosion/cp2077-rain/v1'
    }
}
if (!$VerifyOnly) {
    $recipe = Join-Path $ResearchRoot 'prepare_rain.py'
    if (!(Test-Path -LiteralPath $recipe -PathType Leaf)) { throw "Missing research recipe $recipe. Restore the CP2077 rain research package." }
    & py -3.13 $recipe --output $OutputRoot
    if ($LASTEXITCODE -ne 0) { throw 'CP2077 rain preparation failed' }
}
$manifestPath = Join-Path $OutputRoot 'manifest.json'
if (!(Test-Path -LiteralPath $manifestPath -PathType Leaf)) {
    throw 'Missing CP2077 rain package. Run tools/Prepare-Cp2077-Rain.ps1 or set PHLOSION_CP2077_RAIN_ROOT to a prepared package.'
}
$manifest = Get-Content -LiteralPath $manifestPath -Raw | ConvertFrom-Json
if ($manifest.schema -ne 'cyberpunk.cp2077-rain/v1' -or $manifest.files.Count -ne 9) { throw 'Unsupported CP2077 rain manifest' }
foreach ($file in $manifest.files) {
    if ($file.file -notmatch '^[a-z0-9_]+\.(png|json)$') { throw 'Invalid CP2077 rain package filename' }
    $path = Join-Path $OutputRoot $file.file
    if (!(Test-Path -LiteralPath $path -PathType Leaf) -or (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() -ne $file.sha256) {
        throw "Missing or corrupt CP2077 rain asset: $path"
    }
}
Write-Host "Verified $($manifest.files.Count) private CP2077 rain inputs."
