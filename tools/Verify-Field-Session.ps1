[CmdletBinding()]
param([ValidateSet('opengl','vulkan','d3d12')][string]$OnlyRenderer='',
      [ValidateSet('16x9','21x9')][string]$OnlyAspect='',[switch]$RuntimeOnly)
$ErrorActionPreference='Stop'
$gameRoot=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$output="$gameRoot/artifacts/field-session"
New-Item -ItemType Directory -Force -Path $output | Out-Null
$rules=Get-Content "$gameRoot/config/scenes/outskirt_willie_battle_rules.json" -Raw | ConvertFrom-Json
$rules.pokemon[0] | Add-Member -NotePropertyName hp -NotePropertyValue 50 -Force
$rules | ConvertTo-Json -Depth 30 | Set-Content "$output/rules.json"
$previousProfile=$env:PHLOSION_FIELD_PROFILE_JSON;$previousUi=$env:PHLOSION_FIELD_UI_ROOT
try {
    $env:PHLOSION_FIELD_PROFILE_JSON="$gameRoot/config/scenes/outskirt_field_menu.json"
    $env:PHLOSION_FIELD_UI_ROOT='D:/ProjectData/Games/PokemonCyberpunk/FieldMenus'
    $options=@{}
    if($OnlyRenderer){$options.OnlyRenderer=$OnlyRenderer}
    if($OnlyAspect){$options.OnlyAspect=$OnlyAspect}
    if($RuntimeOnly){$options.RuntimeOnly=$true}
    foreach($phase in @('battle','returned')) {
        $frame=if($phase -eq 'battle'){480}else{550}
        & "$PSScriptRoot/Verify-Outskirt-Encounter.ps1" -Configuration RelWithDebInfo -BattleRules `
            -OnlyPhase resolving -SkipReport -NoFastForward -RulesOverride "$output/rules.json" `
            -ReplayOverride "$gameRoot/tests/field_menu_gamepad_replay.json" `
            -FrameOverride $frame -OutputOverride "$output/$phase" @options
        if($LASTEXITCODE -ne 0){throw "Field session capture failed: $phase"}
    }
    $verify=@($output)
    if($OnlyRenderer){$verify+=@('--apis',$OnlyRenderer)}
    if($OnlyAspect){$verify+=@('--aspects',$OnlyAspect)}
    if($RuntimeOnly){$verify+=@('--hosts','runtime')}
    $ErrorActionPreference='Continue'
    try { & py -3.13 "$PSScriptRoot/verify_field_session.py" @verify; $verifyExit=$LASTEXITCODE }
    finally { $ErrorActionPreference='Stop' }
    if($verifyExit -ne 0){throw 'Field session state oracle failed'}
} finally {
    $env:PHLOSION_FIELD_PROFILE_JSON=$previousProfile;$env:PHLOSION_FIELD_UI_ROOT=$previousUi
}
