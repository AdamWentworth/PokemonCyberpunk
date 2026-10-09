[CmdletBinding()]
param([ValidateSet('opengl','vulkan','d3d12')][string]$OnlyRenderer='',
      [ValidateSet('16x9','21x9')][string]$OnlyAspect='',
      [ValidateSet('root','pda','snag','mail','items','balls','party','summary','closed')][string]$OnlyScreen='',
      [switch]$RuntimeOnly,[switch]$EditorOnly,[string]$OutputRoot='')
$ErrorActionPreference='Stop'
$gameRoot=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$output=if($OutputRoot){[IO.Path]::GetFullPath($OutputRoot)}else{"$gameRoot/artifacts/field-menus"}
$frames=[ordered]@{root=80;pda=238;snag=270;mail=310;items=370;balls=420;party=480;summary=510;closed=575}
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
            -ReplayOverride "$gameRoot/tests/field_menu_replay.json" -FrameOverride $frames[$screen] `
            -OutputOverride "$output/$screen" @options
        if($LASTEXITCODE -ne 0){throw "Field capture failed: $screen"}
    }
    $verify=@($output)
    if($OnlyScreen){$verify+=@('--screens',$OnlyScreen)}
    if($OnlyRenderer){$verify+=@('--apis',$OnlyRenderer)}
    if($OnlyAspect){$verify+=@('--aspects',$OnlyAspect)}
    if($RuntimeOnly){$verify+=@('--hosts','runtime')}
    if($EditorOnly){$verify+=@('--hosts','editor')}
    $ErrorActionPreference='Continue'
    try { & py -3.13 "$PSScriptRoot/verify_field_menus.py" @verify; $verifyExit=$LASTEXITCODE }
    finally { $ErrorActionPreference='Stop' }
    if($verifyExit -ne 0){throw 'Field-menu content qualification failed'}
} finally {
    $env:PHLOSION_FIELD_PROFILE_JSON=$priorProfile;$env:PHLOSION_FIELD_UI_ROOT=$priorUi
}
