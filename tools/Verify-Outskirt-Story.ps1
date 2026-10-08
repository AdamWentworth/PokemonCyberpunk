[CmdletBinding()]
param([ValidateSet('opengl','vulkan','d3d12')][string]$OnlyRenderer='',
      [ValidateSet('spawn','approach','exit','exit-stride','exit-trudly','dialogue','trudly','boarding','seated','departure','pivot','pivot-end','complete','menu','battle','skip','rearmed','replay')][string]$OnlyPhase='',
      [ValidateSet('16x9','21x9')][string]$Aspect='16x9',
      [switch]$RuntimeOnly,[switch]$EditorOnly)
$ErrorActionPreference='Stop'
$gameRoot=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$frames=[ordered]@{spawn=120;approach=100;exit=263;'exit-stride'=278;'exit-trudly'=443;dialogue=663;trudly=833;boarding=1013;seated=1153;departure=1363;pivot=1453;'pivot-end'=1485;complete=1490;menu=1553;battle=1923;skip=220;rearmed=260;replay=430}
$environment=@{
    PHLOSION_OUTSKIRT_STORY_JSON="$gameRoot/config/scenes/outskirt_story.json"
    PHLOSION_OUTSKIRT_STORY_ROOT='D:/ProjectData/Research/PokemonColosseum/OutskirtOpening'
    PHLOSION_FIELD_PROFILE_JSON="$gameRoot/config/scenes/outskirt_field_menu.json"
    PHLOSION_FIELD_UI_ROOT='D:/ProjectData/Games/PokemonCyberpunk/FieldMenus'
    PHLOSION_EXPLORATION_CAPTURE_DRAW_FROM='0'
}
$previous=@{}
foreach($name in $environment.Keys) {
    $previous[$name]=[Environment]::GetEnvironmentVariable($name,'Process')
}
try {
    foreach($name in $environment.Keys) { [Environment]::SetEnvironmentVariable($name,$environment[$name],'Process') }
    foreach($phase in $frames.Keys) {
        if($OnlyPhase -and $OnlyPhase -ne $phase){continue}
        $env:PHLOSION_EXPLORATION_CAPTURE_DRAW_FROM=[string]($frames[$phase]-8)
        $replay = if ($phase -eq 'spawn') { 'outskirt_story_idle_replay.json' } elseif ($phase -in @('skip','rearmed','replay')) { 'outskirt_story_controls_replay.json' } else { 'outskirt_story_replay.json' }
        $options=@{OnlyAspect=$Aspect}
        if($OnlyRenderer){$options.OnlyRenderer=$OnlyRenderer}
        if($RuntimeOnly){$options.RuntimeOnly=$true}
        if($EditorOnly){$options.EditorOnly=$true}
        & "$PSScriptRoot/Verify-Outskirt-Encounter.ps1" -Configuration RelWithDebInfo -BattleRules `
            -OnlyPhase resolving -SkipReport -NoFastForward `
            -RulesOverride "$gameRoot/config/scenes/outskirt_willie_battle_rules.json" `
            -ReplayOverride "$gameRoot/tests/$replay" -FrameOverride $frames[$phase] `
            -OutputOverride "$gameRoot/artifacts/outskirt-story/$phase" @options
        if($LASTEXITCODE -ne 0){throw "Story capture failed: $phase"}
        $verify=@("$gameRoot/artifacts/outskirt-story/$phase",'--phase',$phase,'--aspect',$Aspect)
        if($OnlyRenderer){$verify+=@('--apis',$OnlyRenderer)}
        if($RuntimeOnly){$verify+=@('--hosts','runtime')}
        if($EditorOnly){$verify+=@('--hosts','editor')}
        $ErrorActionPreference='Continue'
        try { & py -3.13 "$PSScriptRoot/verify_outskirt_story.py" @verify; $verifyExit=$LASTEXITCODE }
        finally { $ErrorActionPreference='Stop' }
        if($verifyExit -ne 0){throw "Story content verification failed: $phase"}
    }
} finally {
    foreach($name in $previous.Keys) { [Environment]::SetEnvironmentVariable($name,$previous[$name],'Process') }
}
