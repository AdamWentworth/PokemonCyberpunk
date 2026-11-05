[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$BaseStation,
    [Parameter(Mandatory=$true)][string]$GroundSource,
    [Parameter(Mandatory=$true)][string]$RockSource,
    [Parameter(Mandatory=$true)][string]$RoadSource,
    [Parameter(Mandatory=$true)][string]$MicroblendSource,
    [Parameter(Mandatory=$true)][string]$OutputRoot,
    [string]$Blender='C:/Program Files/Blender Foundation/Blender 4.5/blender.exe',
    [string]$Python='python'
)
$ErrorActionPreference='Stop'
$base=(Resolve-Path -LiteralPath $BaseStation).Path
$output=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
if($base.TrimEnd('\','/') -eq $output.TrimEnd('\','/')){throw 'Surface output must differ from the unmodified base station'}
New-Item -ItemType Directory -Path $output -Force|Out-Null
& $Python (Join-Path $PSScriptRoot 'prepare_outskirt_surfaces.py') --ground $GroundSource --road $RoadSource --rocks $RockSource --micro $MicroblendSource --output (Join-Path $output 'layered-materials')
if($LASTEXITCODE){throw 'Layered surface preparation failed'}
$lod=Join-Path $output '.authoring-lods'
$previousErrorAction=$ErrorActionPreference
try {
    $ErrorActionPreference='Continue' # Blender writes informational diagnostics to stderr.
    & $Blender --background --factory-startup --python-exit-code 1 --python (Join-Path $PSScriptRoot 'prepare_outskirt_static_lods.py') -- --source $RockSource --station-manifest (Join-Path $base 'manifest.json') --output $lod
    $blenderExit=$LASTEXITCODE
} finally {$ErrorActionPreference=$previousErrorAction}
if($blenderExit){throw 'Static rock LOD preparation failed'}
& $Python (Join-Path $PSScriptRoot 'prepare_outskirt_geometry.py') --station $base --rocks $lod --output $output
if($LASTEXITCODE){throw 'Station layered geometry preparation failed'}
Write-Host "Prepared layered station surfaces: $output"
