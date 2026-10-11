[CmdletBinding()]
param([ValidateSet('opengl','vulkan','d3d12')][string]$OnlyRenderer='',
      [ValidateSet('16x9','21x9')][string]$OnlyAspect='', [string]$OnlyScreen='',
      [switch]$RuntimeOnly,[switch]$EditorOnly,[switch]$SkipReport,[string]$OutputRoot='')
$ErrorActionPreference='Stop'
$gameRoot=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$output=if($OutputRoot){[IO.Path]::GetFullPath($OutputRoot)}else{"$gameRoot/artifacts/field-summary"}
$frames=[ordered]@{'party-entering'=121;party=130;action=150;info=195;moves=230;detail=250;swapping=305;reordered=325;
    'espeon-moves'=365;'espeon-detail'=390;ribbons=425;paused=438;'espeon-info'=485;switched=650}
if($OnlyScreen -and -not $frames.Contains($OnlyScreen)){throw "Unknown summary phase: $OnlyScreen"}
$priorProfile=$env:PHLOSION_FIELD_PROFILE_JSON;$priorUi=$env:PHLOSION_FIELD_UI_ROOT
try {
    $env:PHLOSION_FIELD_PROFILE_JSON="$gameRoot/config/scenes/outskirt_field_menu.json"
    $env:PHLOSION_FIELD_UI_ROOT='D:/ProjectData/Games/PokemonCyberpunk/FieldMenus'
    foreach($screen in $frames.Keys) {
        if($OnlyScreen -and $OnlyScreen -ne $screen){continue}
        $options=@{}
        if($OnlyRenderer){$options.OnlyRenderer=$OnlyRenderer}
        if($OnlyAspect){$options.OnlyAspect=$OnlyAspect}
        if($RuntimeOnly){$options.RuntimeOnly=$true}
        if($EditorOnly){$options.EditorOnly=$true}
        & "$PSScriptRoot/Verify-Outskirt-Encounter.ps1" -Configuration RelWithDebInfo -BattleRules `
            -OnlyPhase resolving -SkipReport -NoFastForward `
            -RulesOverride "$gameRoot/config/scenes/outskirt_willie_battle_rules.json" `
            -ReplayOverride "$gameRoot/tests/field_summary_replay.json" -FrameOverride $frames[$screen] `
            -OutputOverride "$output/$screen" @options
        if($LASTEXITCODE -ne 0){throw "Summary capture failed: $screen"}
    }
    if(-not $SkipReport) {
        $verify=@($output)
        if($OnlyScreen){$verify+=@('--screens',$OnlyScreen)}
        if($OnlyRenderer){$verify+=@('--apis',$OnlyRenderer)}
        if($OnlyAspect){$verify+=@('--aspects',$OnlyAspect)}
        if($RuntimeOnly){$verify+=@('--hosts','runtime')}
        if($EditorOnly){$verify+=@('--hosts','editor')}
        $ErrorActionPreference='Continue'
        try { & py -3.13 "$PSScriptRoot/verify_field_summary.py" @verify; $verifyExit=$LASTEXITCODE }
        finally { $ErrorActionPreference='Stop' }
        if($verifyExit -ne 0){throw 'Summary content qualification failed'}
    }
} finally {
    $env:PHLOSION_FIELD_PROFILE_JSON=$priorProfile;$env:PHLOSION_FIELD_UI_ROOT=$priorUi
}
