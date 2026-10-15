[CmdletBinding()]
param(
    [string]$ResearchRoot='D:/Projects/Research/CyberpunkRainResearch',
    [string]$AppearanceProfile=(Join-Path $env:USERPROFILE 'Desktop/Outskirt Stand concept/00_references/desert_detail_v01/json/sagebrush.fp.json'),
    [string]$OutputRoot,
    [string]$Python=(Join-Path $env:USERPROFILE '.cache/codex-runtimes/codex-primary-runtime/dependencies/python/python.exe'),
    [switch]$Force
)
$ErrorActionPreference='Stop'
if (!$OutputRoot) { $OutputRoot=Join-Path $PSScriptRoot '../.phlosion/outskirt-station/v1/foliage' }
$OutputRoot=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
$recipe=Join-Path $PSScriptRoot 'prepare_outskirt_foliage.py'
$manifest=Join-Path $OutputRoot 'manifest.json'
$current=$false
if (!$Force -and (Test-Path -LiteralPath $manifest)) {
    $m=Get-Content -LiteralPath $manifest -Raw | ConvertFrom-Json
    $current=$m.schema -eq 'cyberpunk-foliage-v1' -and $m.recipe_sha256 -eq (Get-FileHash -LiteralPath $recipe -Algorithm SHA256).Hash.ToLowerInvariant()
    $current=$current -and @($m.inputs.PSObject.Properties).Count -eq 9
    $current=$current -and $null -ne $m.inputs.PSObject.Properties[$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($AppearanceProfile)]
    foreach($item in $m.inputs.PSObject.Properties) {
        if (!(Test-Path -LiteralPath $item.Name)) { $current=$false; break }
        $current=$current -and $item.Value -eq (Get-FileHash -LiteralPath $item.Name -Algorithm SHA256).Hash.ToLowerInvariant()
    }
    $current=$current -and @($m.files.PSObject.Properties).Count -eq 6
    foreach($name in @('vertices.f32','indices.u32','color.rgba','color-mips.rgba','noise.rgba','reference.f32')) {
        $path=Join-Path $OutputRoot $name
        if (!(Test-Path -LiteralPath $path)) { $current=$false; break }
        $current=$current -and $m.files.$name -eq (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
    }
}
if ($current) { Write-Host "Foliage package current: $OutputRoot" }
else {
    & $Python $recipe --research $ResearchRoot --out $OutputRoot --appearance-profile $AppearanceProfile
    if ($LASTEXITCODE -ne 0) { throw 'Foliage preparation failed; restore the qualified desert research inputs.' }
}
$vegetation=Join-Path (Split-Path $OutputRoot -Parent) 'vegetation'
if(!(Test-Path -LiteralPath (Join-Path (Split-Path $OutputRoot -Parent) 'encounter.json'))) {
    Write-Host 'Standalone pilot prepared; mixed vegetation requires the station encounter layout.'
    return
}
$arguments=@('--research',$ResearchRoot,'--out',$vegetation)
if($Force){$arguments+='--force'}
& $Python (Join-Path $PSScriptRoot 'prepare_desert_vegetation.py') @arguments
if($LASTEXITCODE -ne 0){throw 'Vegetation preparation failed; restore the private desert texture and mesh inputs.'}
