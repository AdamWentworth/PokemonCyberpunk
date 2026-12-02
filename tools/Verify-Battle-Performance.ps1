[CmdletBinding()]
param(
    [ValidateSet('Debug','RelWithDebInfo','Release')][string]$Configuration='RelWithDebInfo',
    [string]$Output='artifacts/battle-performance/full-render',
    [switch]$Reentry,
    [switch]$ImmediateTrace,
    [ValidateSet('','legacy','noon','dawn','sunset','night')][string]$EnvironmentPreset='',
    [ValidateSet('','clear','cloudy','overcast','cycle')][string]$WeatherPreset='',
    [switch]$DiagnosticCpu,
    [switch]$LegacyEditor
)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/..").Path
$traceNames=@('PHLOSION_BATTLE_PERFORMANCE_TRACE','PHLOSION_BATTLE_PERFORMANCE_DEFERRED','PHLOSION_BATTLE_PERFORMANCE_DIAGNOSTICS','PHLOSION_WORLD_ENVIRONMENT','PHLOSION_WORLD_WEATHER')
$previous=@{}
foreach($name in $traceNames) { $previous[$name]=[Environment]::GetEnvironmentVariable($name,'Process') }
Push-Location $root
try {
    if ($EnvironmentPreset) {$env:PHLOSION_WORLD_ENVIRONMENT=$EnvironmentPreset}
    if ($WeatherPreset) {$env:PHLOSION_WORLD_WEATHER=$WeatherPreset}
    $env:PHLOSION_BATTLE_PERFORMANCE_TRACE='1'
    $env:PHLOSION_BATTLE_PERFORMANCE_DEFERRED=if($ImmediateTrace){'0'}else{'1'}
    $env:PHLOSION_BATTLE_PERFORMANCE_DIAGNOSTICS=if($DiagnosticCpu){'1'}else{'0'}
    New-Item -ItemType Directory -Path $Output -Force | Out-Null
    $binaries=@{}
    $editor=if ($LegacyEditor) {
        "../../Phlosion/PhlosionEngine/build-presentation/$Configuration/PhlosionEditor.exe"
    } else {
        "../../Phlosion/PhlosionEngine/build/$Configuration/qt-editor/PhlosionQtEditor.exe"
    }
    foreach($binary in @("build/$Configuration/CyberpunkRuntime.exe",
        ".phlosion/editor/$Configuration/CyberpunkEditorPlugin.dll",
        ".phlosion/editor/$Configuration/PokemonModelRuntime.dll",
        "build/$Configuration/CyberpunkBattleVfx.dll",$editor)) {
        $binaries[$binary]=(Get-FileHash -Algorithm SHA256 -LiteralPath $binary).Hash.ToLowerInvariant()
    }
    @{captured_utc=[DateTime]::UtcNow.ToString('o');configuration=$Configuration;reentry=[bool]$Reentry;
      editor_host=$(if ($LegacyEditor) { 'legacy' } else { 'qt' });
      deferred_trace=(!$ImmediateTrace);cpu_diagnostics=[bool]$DiagnosticCpu;weather=$env:PHLOSION_WORLD_WEATHER;
      binaries=$binaries;dependencies=[IO.File]::ReadAllText((Join-Path $root 'build/dependency-revisions.txt'))} |
        ConvertTo-Json -Depth 5 | Set-Content -Encoding UTF8 (Join-Path $Output 'manifest.json')
    $replay='tests/outskirt_encounter_replay.json'
    $frame=1490
    if($Reentry) {
        New-Item -ItemType Directory -Path $Output -Force | Out-Null
        $inputReplay=Get-Content $replay -Raw | ConvertFrom-Json
        $inputReplay.events+=@(
            @{frame=1500;type='key';key='Escape';down=$true},
            @{frame=1501;type='key';key='Escape';down=$false},
            @{frame=1730;type='key';key='E';down=$true},
            @{frame=1731;type='key';key='E';down=$false}
        )
        $replay=Join-Path $Output 'reentry-replay.json'
        $inputReplay | ConvertTo-Json -Depth 10 | Set-Content -Encoding UTF8 $replay
        $frame=1830
    }
    & "$PSScriptRoot/Verify-Outskirt-Encounter.ps1" -Configuration $Configuration -BattleRules -Arrival -SkipReport -LegacyEditor:$LegacyEditor `
        -NoFastForward -OnlyAspect 16x9 -OnlyPhase resolving -RulesOverride config/scenes/outskirt_willie_battle_rules.json `
        -ReplayOverride $replay -FrameOverride $frame -OutputOverride $Output
    $ErrorActionPreference='Continue'
    try {
        & py -3.13 "$PSScriptRoot/verify_battle_performance.py" $Output $(if($Reentry){'--reentry'})
        $verifyExit=$LASTEXITCODE
    } finally { $ErrorActionPreference='Stop' }
    if($verifyExit -ne 0){throw 'Full-render battle timing verification failed'}
} finally {
    foreach($name in $traceNames) { [Environment]::SetEnvironmentVariable($name,$previous[$name],'Process') }
    Pop-Location
}
