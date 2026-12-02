[CmdletBinding()]
param(
    [ValidateSet('current','cp2077','cp2077-v2','cp2077-v3','cp2077-v4')][string]$RainStyle = 'cp2077-v4',
    [ValidateSet('auto','vulkan','d3d12')][string]$Renderer = 'auto',
    [ValidateSet('Debug','RelWithDebInfo','Release')][string]$Configuration = 'RelWithDebInfo',
    [ValidateSet('noon','night','sunset','cycle')][string]$EnvironmentPreset = 'noon',
    [ValidateSet('clear','cloudy','overcast','cycle')][string]$WeatherPreset = 'overcast',
    [ValidateSet('muted','current','cp2077')][string]$Audio = 'cp2077',
    [switch]$OutskirtBlockout,
    [switch]$SkipBuild,
    [switch]$Detached,
    [switch]$Probe,
    [string]$ProbeOutputRoot
)
$ErrorActionPreference = 'Stop'
if ($RainStyle -eq 'cp2077') { & "$PSScriptRoot/Prepare-Cp2077-Rain.ps1" -VerifyOnly }
if ($RainStyle -eq 'cp2077-v2') { & "$PSScriptRoot/Prepare-Cp2077-RainV2.ps1" -VerifyOnly }
if ($RainStyle -eq 'cp2077-v4') { & "$PSScriptRoot/Prepare-Cp2077-RainV4.ps1" -VerifyOnly }
elseif ($RainStyle -eq 'cp2077-v3') { & "$PSScriptRoot/Prepare-Cp2077-RainV3.ps1" -VerifyOnly }
Write-Host "Rain comparison: $RainStyle; weather audio: $Audio. CP2077 is an experimental source-derived reconstruction."
$options = @{
    RainStyle=$RainStyle; Configuration=$Configuration
    RainAudio=$(if ($Audio -eq 'current') { 'current' } else { 'cp2077' })
    EnvironmentPreset=$EnvironmentPreset; WeatherPreset=$WeatherPreset
    RainPreset=$(if ($WeatherPreset -eq 'cycle') { 'cycle' } else { 'heavy' })
    MuteWeatherAudio=($Audio -eq 'muted'); OutskirtBlockout=[bool]$OutskirtBlockout
    SkipBuild=[bool]$SkipBuild; Detached=[bool]$Detached; Probe=[bool]$Probe
}
if ($PSBoundParameters.ContainsKey('Renderer')) { $options.Renderer = $Renderer }
if ($ProbeOutputRoot) { $options.ProbeOutputRoot=$ProbeOutputRoot }
& "$PSScriptRoot/Launch-Editor.ps1" @options
