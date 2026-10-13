[CmdletBinding()]
param([ValidateSet('opengl','vulkan','d3d12')][string]$OnlyRenderer='',
      [string]$OnlyPhase='entry',
      [ValidateSet('16x9','21x9')][string]$Aspect='16x9',
      [switch]$RuntimeOnly,[switch]$EditorOnly,[switch]$FullDraws,[string]$OutputRoot='')
$ErrorActionPreference='Stop'
$gameRoot=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$output=if($OutputRoot){[IO.Path]::GetFullPath($OutputRoot)}else{"$gameRoot/artifacts/outskirt-interior"}
$phases=Get-Content "$gameRoot/tests/outskirt_interior_phases.json" -Raw | ConvertFrom-Json
$phase=$phases.$OnlyPhase
if(-not $phase){throw "Unknown interior phase: $OnlyPhase"}
$environment=@{
    PHLOSION_OUTSKIRT_STORY_JSON="$gameRoot/config/scenes/outskirt_story.json"
    PHLOSION_OUTSKIRT_STORY_ROOT='D:/ProjectData/Research/PokemonColosseum/OutskirtOpening'
    PHLOSION_OUTSKIRT_INTERIOR_JSON="$gameRoot/config/scenes/outskirt_interior.json"
    PHLOSION_OUTSKIRT_INTERIOR_ROOT='D:/ProjectData/Research/PokemonColosseum/OutskirtInterior'
    PHLOSION_FIELD_PROFILE_JSON="$gameRoot/config/scenes/outskirt_field_menu.json"
    PHLOSION_FIELD_UI_ROOT='D:/ProjectData/Games/PokemonCyberpunk/FieldMenus'
    PHLOSION_EXPLORATION_CAPTURE_DRAW_FROM=$(if ($FullDraws) {'0'} else {[string]($phase.frame-8)})
}
$previous=@{}
foreach($name in $environment.Keys){$previous[$name]=[Environment]::GetEnvironmentVariable($name,'Process')}
try {
    foreach($name in $environment.Keys){[Environment]::SetEnvironmentVariable($name,$environment[$name],'Process')}
    $options=@{OnlyAspect=$Aspect}
    if($OnlyRenderer){$options.OnlyRenderer=$OnlyRenderer}
    if($RuntimeOnly){$options.RuntimeOnly=$true}
    if($EditorOnly){$options.EditorOnly=$true}
    & "$PSScriptRoot/Verify-Outskirt-Encounter.ps1" -Configuration RelWithDebInfo -BattleRules `
        -OnlyPhase resolving -SkipReport -NoFastForward `
        -RulesOverride "$gameRoot/config/scenes/outskirt_willie_battle_rules.json" `
        -ReplayOverride "$gameRoot/tests/$($phase.replay)" -FrameOverride $phase.frame `
        -OutputOverride "$output/$OnlyPhase" @options
    if($LASTEXITCODE -ne 0){throw "Interior capture failed: $OnlyPhase"}
    $verify=@("$output/$OnlyPhase",'--phase',$OnlyPhase,'--aspect',$Aspect)
    if($OnlyRenderer){$verify+=@('--apis',$OnlyRenderer)}
    if($RuntimeOnly){$verify+=@('--hosts','runtime')}
    if($EditorOnly){$verify+=@('--hosts','editor')}
    $ErrorActionPreference='Continue'
    try { & py -3.13 "$PSScriptRoot/verify_outskirt_interior.py" @verify; $verifyExit=$LASTEXITCODE }
    finally { $ErrorActionPreference='Stop' }
    if($verifyExit -ne 0){throw "Interior content verification failed: $OnlyPhase"}
} finally {
    foreach($name in $previous.Keys){[Environment]::SetEnvironmentVariable($name,$previous[$name],'Process')}
}
