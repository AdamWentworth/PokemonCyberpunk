[CmdletBinding()]
param(
    [ValidateSet('Debug','RelWithDebInfo','Release')][string]$Configuration='RelWithDebInfo',
    [switch]$Probe,
    [ValidateSet('16x9','21x9')][string]$OnlyAspect='',
    [string[]]$Cases=@(),
    [string]$Output='artifacts/battle-arrival/acceptance',
    [string]$VfxLibraryRoot,
    [string]$BuildDirectory,
    [switch]$LegacyEditor
)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/..").Path
$previousEnvironment=$env:PHLOSION_WORLD_ENVIRONMENT
$previousWeather=$env:PHLOSION_WORLD_WEATHER
$previousQuality=$env:CYBERPUNK_GRAPHICS_QUALITY
$previousGraphicsSettings=$env:CYBERPUNK_GRAPHICS_SETTINGS_PATH
$previousVfxRoot=$env:PHLOSION_VFX_LIBRARY_ROOT
$captureBuild = if ($BuildDirectory) { (Resolve-Path -LiteralPath $BuildDirectory).Path } else { 'build' }
Push-Location $root
try {
    $env:PHLOSION_WORLD_ENVIRONMENT='legacy'
    $env:PHLOSION_WORLD_WEATHER='clear'
    $out=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Output)
    New-Item -ItemType Directory -Path $out -Force | Out-Null
    $env:CYBERPUNK_GRAPHICS_QUALITY='medium'
    $env:CYBERPUNK_GRAPHICS_SETTINGS_PATH=Join-Path $out 'graphics-settings.json'
    $env:PHLOSION_VFX_LIBRARY_ROOT=if($VfxLibraryRoot) { (Resolve-Path -LiteralPath $VfxLibraryRoot).Path }
        else { (Resolve-Path -LiteralPath "$root/../../VFX/VFXLibrary").Path }
    $definitions=Get-Content tests/fixtures/battle_arrival_cases.json -Raw | ConvertFrom-Json
    $ball=Get-Content config/assets/battle_pokeball.json -Raw | ConvertFrom-Json
    $ballPath=Join-Path "$root/config/assets" $ball.model
    if((Get-FileHash -LiteralPath $ballPath -Algorithm SHA256).Hash.ToLowerInvariant() -ne $ball.sha256) {
        throw 'Battle ball model differs from the pinned private publication'
    }
    foreach($selected in $Cases) {
        if($selected -notin $definitions.PSObject.Properties.Name){throw "Unknown arrival case: $selected"}
    }
    $replay=Get-Content tests/outskirt_encounter_replay.json -Raw | ConvertFrom-Json
    $replay.events+=@(
        @{frame=1500;type='key';key='Escape';down=$true},
        @{frame=1501;type='key';key='Escape';down=$false}
    )
    $exitReplay=Join-Path $out 'exit-replay.json'
    $replay | ConvertTo-Json -Depth 10 | Set-Content -Encoding UTF8 $exitReplay
    $resetReplay=Join-Path $out 'reset-replay.json'
    $reset=Get-Content tests/outskirt_encounter_replay.json -Raw | ConvertFrom-Json
    $reset.events+=@(@{frame=700;type='key';key='R';down=$true},@{frame=701;type='key';key='R';down=$false})
    $reset | ConvertTo-Json -Depth 10 | Set-Content -Encoding UTF8 $resetReplay
    foreach($case in $definitions.PSObject.Properties) {
        if($Cases.Count -and $case.Name -notin $Cases){continue}
        $caseOutput=Join-Path $out $case.Name
        New-Item -ItemType Directory -Path $caseOutput -Force | Out-Null
        $binaries=@{}
        $captureBinaries=@("$captureBuild/$Configuration/CyberpunkRuntime.exe",
            ".phlosion/editor/$Configuration/CyberpunkEditorPlugin.dll",
            ".phlosion/editor/$Configuration/PokemonModelRuntime.dll",
            "$captureBuild/$Configuration/CyberpunkBattleRules.dll","$captureBuild/$Configuration/CyberpunkBattleVfx.dll")
        $editorHost = 'runtime-only'
        if (!$Probe -and $case.Value.matrix) {
            $editorHost = if ($LegacyEditor) { 'legacy' } else { 'qt' }
            $captureBinaries += if ($LegacyEditor) {
                "../../Phlosion/PhlosionEngine/build-presentation/$Configuration/PhlosionEditor.exe"
            } else {
                "../../Phlosion/PhlosionEngine/build/$Configuration/qt-editor/PhlosionQtEditor.exe"
            }
        }
        foreach($binary in $captureBinaries) {
            $binaries[$binary]=(Get-FileHash -Algorithm SHA256 -LiteralPath $binary).Hash.ToLowerInvariant()
        }
        @{captured_utc=[DateTime]::UtcNow.ToString('o');configuration=$Configuration;case=$case.Name;editor_host=$editorHost;
          environment='legacy';weather='clear';quality='medium';
          binaries=$binaries;camera_recipe=(Get-FileHash config/scenes/outskirt_battle_opening.json).Hash;
          release_effects=@{
            player=(Get-FileHash "$env:PHLOSION_VFX_LIBRARY_ROOT/effects/colosseum/pokemon-sendout/poke-ball/double-player-native.vfx.json").Hash;
            enemy=(Get-FileHash "$env:PHLOSION_VFX_LIBRARY_ROOT/effects/colosseum/pokemon-sendout/poke-ball/double-enemy-native.vfx.json").Hash
          };
          ball_model=$ball;
          dependencies=[IO.File]::ReadAllText((Join-Path (Resolve-Path -LiteralPath $captureBuild).Path 'dependency-revisions.txt'))} |
            ConvertTo-Json -Depth 5 | Set-Content -Encoding UTF8 (Join-Path $caseOutput 'manifest.json')
        $captureOptions=@{
            Configuration=$Configuration;BattleRules=$true;Arrival=$true;SkipReport=$true;LegacyEditor=$LegacyEditor
            VfxLibraryRoot=$env:PHLOSION_VFX_LIBRARY_ROOT
            OnlyPhase='resolving';RulesOverride=(Join-Path $root 'config/scenes/outskirt_willie_battle_rules.json')
            ReplayOverride=$(if($case.Value.exit){$exitReplay}elseif($case.Value.reset){$resetReplay}else{Join-Path $root 'tests/outskirt_encounter_replay.json'})
            FrameOverride=$(if($case.Value.frame){$case.Value.frame}else{45+$case.Value.tick});OutputOverride=$caseOutput
        }
        if ($BuildDirectory) { $captureOptions.BuildDirectory = $captureBuild }
        if($Probe -or -not $case.Value.matrix){$captureOptions.OnlyRenderer=(@(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1")))[0];$captureOptions.OnlyAspect='16x9';$captureOptions.RuntimeOnly=$true}
        if($OnlyAspect){$captureOptions.OnlyAspect=$OnlyAspect}
        & "$PSScriptRoot/Verify-Outskirt-Encounter.ps1" @captureOptions
        $ErrorActionPreference='Continue'
        try {
            & py -3.13 "$PSScriptRoot/verify_battle_arrival.py" $out --cases $case.Name $(if($Probe){'--probe'}) $(if($OnlyAspect){'--aspect';$OnlyAspect})
            $verifyExit=$LASTEXITCODE
        } finally { $ErrorActionPreference='Stop' }
        if($verifyExit -ne 0){throw "Arrival oracle failed: $($case.Name)"}
    }
} finally {
    $env:PHLOSION_WORLD_ENVIRONMENT=$previousEnvironment
    $env:PHLOSION_WORLD_WEATHER=$previousWeather
    $env:CYBERPUNK_GRAPHICS_QUALITY=$previousQuality
    $env:CYBERPUNK_GRAPHICS_SETTINGS_PATH=$previousGraphicsSettings
    $env:PHLOSION_VFX_LIBRARY_ROOT=$previousVfxRoot
    Pop-Location
}
