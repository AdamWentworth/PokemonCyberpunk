[CmdletBinding()]
param(
    [ValidateSet('Debug','RelWithDebInfo','Release')][string]$Configuration='RelWithDebInfo',
    [string]$BakerExecutable,
    [string]$StationDirectory,
    [switch]$Force
)
$ErrorActionPreference='Stop'
$projectRoot=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
if(!$StationDirectory){$StationDirectory=Join-Path $projectRoot '.phlosion/outskirt-station/v1'}
$station=(Resolve-Path -LiteralPath $StationDirectory).Path
$engineRoot=(Resolve-Path (Join-Path $projectRoot '../../Phlosion/PhlosionEngine')).Path
if(!$BakerExecutable){$BakerExecutable=Join-Path $engineRoot "build-presentation/$Configuration/PhlosionIndirectBake.exe"}
if(!(Test-Path -LiteralPath $BakerExecutable)){
    & cmake --build (Join-Path $engineRoot 'build-presentation') --config $Configuration --target PhlosionIndirectBake
    if($LASTEXITCODE){throw 'Indirect transport baker build failed'}
}
$profile=Get-Content -LiteralPath (Join-Path $station 'profile.json') -Raw|ConvertFrom-Json
$request=Get-Content -LiteralPath (Join-Path $projectRoot 'config/environment/outskirt_indirect_bake.json') -Raw|ConvertFrom-Json
$channels=[ordered]@{};$factors=[ordered]@{}
for($i=0;$i -lt $profile.fixtures.Count;$i++){
    $fixture=$profile.fixtures[$i]
    $channels[$fixture.material]=$i
    $factors[$fixture.material]=if($fixture.rectangle){@(0,0,0)}else{@(1,1,1)}
}
$request|Add-Member -NotePropertyName emission_channels -NotePropertyValue $channels
$request|Add-Member -NotePropertyName emission_factors -NotePropertyValue $factors
foreach($name in @('layered_material_package','static_lod_package')){
    if($profile.PSObject.Properties.Name -contains $name){
        $request|Add-Member -NotePropertyName $name -NotePropertyValue $profile.$name
        $sidecar=Join-Path $station $profile.$name
        $request|Add-Member -NotePropertyName ($name+'_sha256') -NotePropertyValue (Get-FileHash -LiteralPath $sidecar).Hash
    }
}
$requestPath=Join-Path $station 'indirect-request.json'
$requestText=$request|ConvertTo-Json -Depth 10 -Compress
if(!(Test-Path -LiteralPath $requestPath) -or (Get-Content -LiteralPath $requestPath -Raw).Trim() -ne $requestText){
    Set-Content -LiteralPath $requestPath -Value $requestText -Encoding UTF8
}
$cachePath=Join-Path $station 'indirect-transport.gi'
$metadataPath=Join-Path $station 'indirect-transport.meta.json'
$identity=@{
    schema='cyberpunk-indirect-cache-v1'
    geometry=(Get-FileHash -LiteralPath (Join-Path $station 'station.glb')).Hash
    request=(Get-FileHash -LiteralPath $requestPath).Hash
    baker=(Get-FileHash -LiteralPath $BakerExecutable).Hash
}
if(!$Force -and (Test-Path -LiteralPath $metadataPath) -and (Test-Path -LiteralPath $cachePath)){
    $old=Get-Content -LiteralPath $metadataPath -Raw|ConvertFrom-Json
    if($old.schema -eq $identity.schema -and $old.geometry -eq $identity.geometry -and
       $old.request -eq $identity.request -and $old.baker -eq $identity.baker -and
       $old.transport -eq (Get-FileHash -LiteralPath $cachePath).Hash){
        Write-Host 'Station indirect transport is current.';return
    }
}
$next=Join-Path $station ('indirect-transport-'+[guid]::NewGuid().ToString('N')+'.gi')
& $BakerExecutable (Join-Path $station 'station.glb') $requestPath $next
if($LASTEXITCODE){throw 'Station indirect transport bake failed'}
Move-Item -LiteralPath $next -Destination $cachePath -Force
$identity.transport=(Get-FileHash -LiteralPath $cachePath).Hash
$identity|ConvertTo-Json|Set-Content -LiteralPath $metadataPath
Write-Host 'Prepared station indirect surface transport and distant terrain.'
