[CmdletBinding()]
param(
    [ValidateSet('opengl','vulkan','d3d12')][string]$Renderer = 'opengl',
    [ValidateSet('16:9','21:9')][string]$GameAspect = '16:9',
    [ValidateSet('legacy','noon','dawn','sunset','night','cycle')][string]$EnvironmentPreset = 'cycle',
    [ValidateSet('clear','cloudy','overcast','cycle')][string]$WeatherPreset = 'cycle',
    [ValidateSet('cycle','light','steady','heavy')][string]$RainPreset = 'cycle',
    [switch]$SkipOpening,
    [switch]$MuteWeatherAudio,
    [switch]$SkipBuild,
    [switch]$Probe,
    [string]$ProbeOutputRoot,
    [switch]$Detached
)
$ErrorActionPreference = 'Stop'
$PSBoundParameters['Renderer'] = $Renderer
& (Join-Path $PSScriptRoot 'Launch-Editor.ps1') -ColosseumOutskirt @PSBoundParameters
