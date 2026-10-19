[CmdletBinding()]
param(
    [string]$OutputRoot,
    [string]$Python=(Join-Path $env:USERPROFILE '.cache/codex-runtimes/codex-primary-runtime/dependencies/python/python.exe'),
    [switch]$Force
)
$ErrorActionPreference='Stop'
if (!$OutputRoot) { $OutputRoot=Join-Path $PSScriptRoot '../.phlosion/outskirt-station/v1/foliage' }
$OutputRoot=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
$vegetation=Join-Path (Split-Path $OutputRoot -Parent) 'vegetation'
if ($Force) {
    & $Python (Join-Path $PSScriptRoot 'prepare_outskirt_foliage.py') --out $OutputRoot
    if ($LASTEXITCODE -ne 0) { throw 'Foliage authoring failed' }
    if (Test-Path -LiteralPath (Join-Path (Split-Path $OutputRoot -Parent) 'encounter.json')) {
        & $Python (Join-Path $PSScriptRoot 'prepare_desert_vegetation.py') --out $vegetation
        if ($LASTEXITCODE -ne 0) { throw 'Vegetation authoring failed' }
    }
} else {
    & (Join-Path $PSScriptRoot 'Prepare-EnvironmentPackage.ps1') -Id 'outskirt-foliage-v1' -OutputRoot $OutputRoot
    if (Test-Path -LiteralPath (Join-Path (Split-Path $OutputRoot -Parent) 'encounter.json')) {
        & (Join-Path $PSScriptRoot 'Prepare-EnvironmentPackage.ps1') -Id 'outskirt-vegetation-v1' -OutputRoot $vegetation
    }
}
