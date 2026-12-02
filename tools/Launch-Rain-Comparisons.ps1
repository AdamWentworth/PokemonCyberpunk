[CmdletBinding()]
param(
    [ValidateSet('auto','vulkan','d3d12')][string]$Renderer='auto',
    [string]$RainComparison='rain/cp2077-heavy',
    [switch]$SkipBuild,
    [switch]$Detached
)
$ErrorActionPreference='Stop'
& "$PSScriptRoot/Prepare-Cp2077-RainV4.ps1" -VerifyOnly
& py -3.13 "$PSScriptRoot/prepare_cp2077_rain_audio.py" --verify-only
if ($LASTEXITCODE -ne 0) { throw 'Prepare the private CP2077 audio before comparing rain.' }
$options = @{ RainComparison=$RainComparison; SkipBuild=$SkipBuild; Detached=$Detached }
if ($PSBoundParameters.ContainsKey('Renderer')) { $options.Renderer = $Renderer }
& "$PSScriptRoot/Launch-Editor.ps1" @options
