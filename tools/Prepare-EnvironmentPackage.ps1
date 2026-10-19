[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$Id,
    [string]$OutputRoot,
    [switch]$VerifyOnly
)
$ErrorActionPreference = 'Stop'
$action = if ($VerifyOnly) { 'verify' } else { 'ensure' }
$arguments = @($action, '--id', $Id)
if ($OutputRoot) { $arguments += @('--target', $OutputRoot) }
& py -3.13 (Join-Path $PSScriptRoot 'asset_packages.py') @arguments
if ($LASTEXITCODE -ne 0) {
    throw "Prepared package $Id is missing or changed. See docs/ENVIRONMENT_ASSETS.md for restoration and explicit authoring."
}
