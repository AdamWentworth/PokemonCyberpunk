[CmdletBinding()]
param(
    [ValidateSet('Debug','RelWithDebInfo','Release')][string]$Configuration='RelWithDebInfo',
    [string]$Output='artifacts/battle-performance/full-render',
    [switch]$Reentry
)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/..").Path
$previous=[Environment]::GetEnvironmentVariable('PHLOSION_BATTLE_PERFORMANCE_TRACE','Process')
Push-Location $root
try {
    $env:PHLOSION_BATTLE_PERFORMANCE_TRACE='1'
    New-Item -ItemType Directory -Path $Output -Force | Out-Null
    $binaries=@{}
    foreach($binary in @("build/$Configuration/CyberpunkPreviewRuntime.exe",
        ".phlosion/editor/$Configuration/CyberpunkEditorPlugin.dll",
        ".phlosion/editor/$Configuration/PokemonModelRuntime.dll",
        "build/$Configuration/CyberpunkBattleVfx.dll",
        "../../Phlosion/PhlosionEngine/build-presentation/$Configuration/PhlosionEditor.exe")) {
        $binaries[$binary]=(Get-FileHash -Algorithm SHA256 -LiteralPath $binary).Hash.ToLowerInvariant()
    }
    @{captured_utc=[DateTime]::UtcNow.ToString('o');configuration=$Configuration;reentry=[bool]$Reentry;
      binaries=$binaries;dependencies=(Get-Content build/dependency-revisions.txt -Raw)} |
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
    & "$PSScriptRoot/Verify-Outskirt-Encounter.ps1" -Configuration $Configuration -BattleRules -Arrival -SkipReport `
        -NoFastForward -OnlyAspect 16x9 -OnlyPhase resolving -RulesOverride config/scenes/outskirt_willie_battle_rules.json `
        -ReplayOverride $replay -FrameOverride $frame -OutputOverride $Output
    & py -3.13 "$PSScriptRoot/verify_battle_performance.py" $Output $(if($Reentry){'--reentry'})
    if($LASTEXITCODE -ne 0){throw 'Full-render battle timing verification failed'}
} finally {
    [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_PERFORMANCE_TRACE',$previous,'Process')
    Pop-Location
}
