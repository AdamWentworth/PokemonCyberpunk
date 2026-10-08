[CmdletBinding()]
param([ValidateSet('opengl','vulkan','d3d12')][string]$OnlyRenderer='',
      [ValidateSet('map','returned','second-map','second-return','completed-map','completed-return')][string]$OnlyPhase='',
      [ValidateSet('16x9','21x9')][string]$Aspect='16x9',
      [switch]$RuntimeOnly,[switch]$EditorOnly)
$ErrorActionPreference='Stop'
$gameRoot=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$frames=[ordered]@{map=280;returned=420;'second-map'=750;'second-return'=850;'completed-map'=1800;'completed-return'=1900}
$environment=@{
    PHLOSION_OUTSKIRT_STORY_JSON="$gameRoot/config/scenes/outskirt_story.json"
    PHLOSION_OUTSKIRT_STORY_ROOT='D:/ProjectData/Research/PokemonColosseum/OutskirtOpening'
    PHLOSION_FIELD_PROFILE_JSON="$gameRoot/config/scenes/outskirt_field_menu.json"
    PHLOSION_FIELD_UI_ROOT='D:/ProjectData/Games/PokemonCyberpunk/FieldMenus'
    PHLOSION_EXPLORATION_CAPTURE_DRAW_FROM='0'
}
$previous=@{}
foreach($name in $environment.Keys){$previous[$name]=[Environment]::GetEnvironmentVariable($name,'Process')}
try {
    foreach($name in $environment.Keys){[Environment]::SetEnvironmentVariable($name,$environment[$name],'Process')}
    foreach($phase in $frames.Keys) {
        if($OnlyPhase -and $OnlyPhase -ne $phase){continue}
        $env:PHLOSION_EXPLORATION_CAPTURE_DRAW_FROM=[string]($frames[$phase]-8)
        $replay=if($phase -like 'completed-*'){'outskirt_map_completed_replay.json'}else{'outskirt_map_replay.json'}
        $options=@{OnlyAspect=$Aspect}
        if($OnlyRenderer){$options.OnlyRenderer=$OnlyRenderer}
        if($RuntimeOnly){$options.RuntimeOnly=$true}
        if($EditorOnly){$options.EditorOnly=$true}
        & "$PSScriptRoot/Verify-Outskirt-Encounter.ps1" -Configuration RelWithDebInfo -BattleRules `
            -OnlyPhase resolving -SkipReport -NoFastForward `
            -RulesOverride "$gameRoot/config/scenes/outskirt_willie_battle_rules.json" `
            -ReplayOverride "$gameRoot/tests/$replay" -FrameOverride $frames[$phase] `
            -OutputOverride "$gameRoot/artifacts/outskirt-map/$phase" @options
        if($LASTEXITCODE -ne 0){throw "Map capture failed: $phase"}
        $verify=@("$gameRoot/artifacts/outskirt-map/$phase",'--phase',$phase,'--aspect',$Aspect)
        if($OnlyRenderer){$verify+=@('--apis',$OnlyRenderer)}
        if($RuntimeOnly){$verify+=@('--hosts','runtime')}
        if($EditorOnly){$verify+=@('--hosts','editor')}
        $ErrorActionPreference='Continue'
        try { & py -3.13 "$PSScriptRoot/verify_outskirt_map.py" @verify; $verifyExit=$LASTEXITCODE }
        finally { $ErrorActionPreference='Stop' }
        if($verifyExit -ne 0){throw "Map content verification failed: $phase"}
    }
} finally {
    foreach($name in $previous.Keys){[Environment]::SetEnvironmentVariable($name,$previous[$name],'Process')}
}
