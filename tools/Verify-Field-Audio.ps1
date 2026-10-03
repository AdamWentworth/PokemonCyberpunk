[CmdletBinding()]
param([switch]$NullOutput,[switch]$Pda)
$ErrorActionPreference='Stop'
$gameRoot=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$frames=[ordered]@{playing=92;'focus-lost'=96;paused=125;resumed=135}
$replay='field_menu_audio_replay.json';$output='field-audio'
if($Pda){$frames=[ordered]@{paused=132;playing=147;'focus-lost'=155;resumed=170};$replay='field_pda_audio_replay.json';$output='field-pda-audio'}
$names=@('PHLOSION_FIELD_PROFILE_JSON','PHLOSION_FIELD_UI_ROOT','PHLOSION_FIELD_AUDIO_OUTPUT')
$previous=@{}
foreach($name in $names){$previous[$name]=[Environment]::GetEnvironmentVariable($name,'Process')}
try {
    $env:PHLOSION_FIELD_PROFILE_JSON="$gameRoot/config/scenes/outskirt_field_menu.json"
    $env:PHLOSION_FIELD_UI_ROOT='D:/ProjectData/Games/PokemonCyberpunk/FieldMenus'
    $env:PHLOSION_FIELD_AUDIO_OUTPUT=if($NullOutput){'0'}else{'1'}
    foreach($phase in $frames.Keys) {
        & "$PSScriptRoot/Verify-Outskirt-Encounter.ps1" -Configuration RelWithDebInfo -BattleRules `
            -OnlyPhase resolving -SkipReport -NoFastForward -OnlyRenderer d3d12 -OnlyAspect 16x9 `
            -RulesOverride "$gameRoot/config/scenes/outskirt_willie_battle_rules.json" `
            -ReplayOverride "$gameRoot/tests/$replay" -FrameOverride $frames[$phase] `
            -OutputOverride "$gameRoot/artifacts/$output/$phase"
        if($LASTEXITCODE -ne 0){throw "Field audio capture failed: $phase"}
    }
    $arguments=@("$gameRoot/artifacts/$output")
    if($Pda){$arguments+='--pda'}
    if($NullOutput){$arguments+='--null-output'}
    $ErrorActionPreference='Continue'
    try { & py -3.13 "$PSScriptRoot/verify_field_audio.py" @arguments; $verifyExit=$LASTEXITCODE }
    finally { $ErrorActionPreference='Stop' }
    if($verifyExit -ne 0){throw 'Field audio lifecycle qualification failed'}
} finally {
    foreach($name in $names){[Environment]::SetEnvironmentVariable($name,$previous[$name],'Process')}
}
