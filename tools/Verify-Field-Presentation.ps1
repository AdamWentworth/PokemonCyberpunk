[CmdletBinding()]
param([ValidateSet('opengl','vulkan','d3d12')][string]$OnlyRenderer='',
      [ValidateSet('16x9','21x9')][string]$OnlyAspect='',
      [ValidateSet('opening','open','selecting','pda-root-exit','pda-entering','pda-unfold','pda-panels','pda-cursor-first','pda','pda-cursor-last','pocket-right','pocket-left','closing','closed')][string]$OnlyScreen='',
      [switch]$RuntimeOnly,[switch]$EditorOnly)
$ErrorActionPreference='Stop'
$gameRoot=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$frames=[ordered]@{opening=96;open=110;selecting=129;'pda-root-exit'=158;'pda-entering'=184;'pda-unfold'=206;'pda-panels'=229;'pda-cursor-first'=280;pda=310;'pda-cursor-last'=330;'pocket-right'=418;'pocket-left'=463;closing=536;closed=556}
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
            -ReplayOverride "$gameRoot/tests/field_menu_presentation_replay.json" -FrameOverride $frames[$screen] `
            -OutputOverride "$gameRoot/artifacts/field-presentation/$screen" @options
        if($LASTEXITCODE -ne 0){throw "Field capture failed: $screen"}
    }
    $verify=@("$gameRoot/artifacts/field-presentation")
    if($OnlyScreen){$verify+=@('--screens',$OnlyScreen)}
    if($OnlyRenderer){$verify+=@('--apis',$OnlyRenderer)}
    if($OnlyAspect){$verify+=@('--aspects',$OnlyAspect)}
    if($RuntimeOnly){$verify+=@('--hosts','runtime')}
    if($EditorOnly){$verify+=@('--hosts','editor')}
    $ErrorActionPreference='Continue'
    try { & py -3.13 "$PSScriptRoot/verify_field_presentation.py" @verify; $verifyExit=$LASTEXITCODE }
    finally { $ErrorActionPreference='Stop' }
    if($verifyExit -ne 0){throw 'Field-menu content qualification failed'}
} finally {
    $env:PHLOSION_FIELD_PROFILE_JSON=$priorProfile;$env:PHLOSION_FIELD_UI_ROOT=$priorUi
}
