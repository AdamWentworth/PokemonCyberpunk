[CmdletBinding()]
param(
    [ValidateSet('Debug','RelWithDebInfo','Release')][string]$Configuration='RelWithDebInfo',
    [string]$BakerExecutable,
    [switch]$Force
)
$ErrorActionPreference='Stop'
$projectRoot=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$station=Join-Path $projectRoot '.phlosion/outskirt-station/v1'
$engineRoot=(Resolve-Path (Join-Path $projectRoot '../../Phlosion/PhlosionEngine')).Path
if(!$BakerExecutable){$BakerExecutable=Join-Path $engineRoot "build-presentation/$Configuration/PhlosionDiffuseProbeBake.exe"}
if(!(Test-Path -LiteralPath $BakerExecutable)){
    & cmake --build (Join-Path $engineRoot 'build-presentation') --config $Configuration --target PhlosionDiffuseProbeBake
    if($LASTEXITCODE){throw 'Diffuse probe baker build failed'}
}
$profile=Get-Content -LiteralPath (Join-Path $station 'profile.json') -Raw|ConvertFrom-Json
$request=Get-Content -LiteralPath (Join-Path $projectRoot 'config/environment/outskirt_diffuse_bake.json') -Raw|ConvertFrom-Json
$sources=@($profile.fixtures|Where-Object rectangle|ForEach-Object {
    [ordered]@{position=$_.rectangle.position;half_u=$_.rectangle.half_u;half_v=$_.rectangle.half_v;range=$_.rectangle.range}
})
$request|Add-Member -NotePropertyName sources -NotePropertyValue $sources
$requestPath=Join-Path $station 'diffuse-request.json'
$requestText=$request|ConvertTo-Json -Depth 10 -Compress
# Stable request serialization avoids rebaking for emission/color/condition edits.
if(!(Test-Path -LiteralPath $requestPath) -or (Get-Content -LiteralPath $requestPath -Raw).Trim() -ne $requestText){
    Set-Content -LiteralPath $requestPath -Value $requestText -Encoding UTF8
}
$cachePath=Join-Path $station 'diffuse-probes.json'
$metadataPath=Join-Path $station 'diffuse-probes.meta.json'
$identity=@{
    schema='cyberpunk-diffuse-cache-v1'
    geometry=(Get-FileHash -LiteralPath (Join-Path $station 'station.glb')).Hash
    request=(Get-FileHash -LiteralPath $requestPath).Hash
    baker=(Get-FileHash -LiteralPath $BakerExecutable).Hash
}
if(!$Force -and (Test-Path -LiteralPath $metadataPath) -and (Test-Path -LiteralPath $cachePath)){
    $old=Get-Content -LiteralPath $metadataPath -Raw|ConvertFrom-Json
    if($old.schema -eq $identity.schema -and $old.geometry -eq $identity.geometry -and
       $old.request -eq $identity.request -and $old.baker -eq $identity.baker -and
       $old.transport -eq (Get-FileHash -LiteralPath $cachePath).Hash){
        Write-Host 'Station diffuse transport is current.';return
    }
}
$next=Join-Path $station ('diffuse-probes-'+[guid]::NewGuid().ToString('N')+'.json')
& $BakerExecutable (Join-Path $station 'station.glb') $requestPath $next
if($LASTEXITCODE){throw 'Station diffuse transport bake failed'}
$result=Get-Content -LiteralPath $next -Raw|ConvertFrom-Json
if($result.schema -ne 'phlosion-diffuse-transport-v1' -or @($result.validity|Where-Object {$_ -eq 1}).Count -lt 24){
    throw "Station diffuse bake has insufficient valid probes; inspect $next"
}
Move-Item -LiteralPath $next -Destination $cachePath -Force
$identity.transport=(Get-FileHash -LiteralPath $cachePath).Hash
$identity|ConvertTo-Json|Set-Content -LiteralPath $metadataPath
Write-Host "Prepared station colored bounce: $($result.validity.Count) probes, $($result.sources.Count) sources."
