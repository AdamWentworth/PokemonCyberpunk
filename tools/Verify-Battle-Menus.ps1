[CmdletBinding()]
param([ValidateSet('opengl','vulkan','d3d12')][string]$OnlyRenderer='',
      [ValidateSet('16x9','21x9')][string]$OnlyAspect='',
      [string]$OnlyScreen='', [switch]$RuntimeOnly, [switch]$EditorOnly, [switch]$AudioOutput,
      [switch]$AfterArrival,[string]$OutputRoot='')
$ErrorActionPreference='Stop'
$gameRoot=(Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$frames=[ordered]@{party=80;info=115;paused=165;ribbons=200;espeon=235;switch=265;closed=305;
    items=338;balls=370;invalid=435;queued=480;reserved=520;healed=590;returned=1830}
if($OnlyScreen -and !$frames.Contains($OnlyScreen)){throw "Unknown battle menu phase: $OnlyScreen"}
$priorProfile=$env:PHLOSION_FIELD_PROFILE_JSON;$priorUi=$env:PHLOSION_FIELD_UI_ROOT
$priorAudio=$env:PHLOSION_FIELD_AUDIO_OUTPUT
try {
    $env:PHLOSION_FIELD_PROFILE_JSON="$gameRoot/config/scenes/outskirt_field_menu.json"
    $env:PHLOSION_FIELD_UI_ROOT='D:/ProjectData/Games/PokemonCyberpunk/FieldMenus'
    $env:PHLOSION_FIELD_AUDIO_OUTPUT=if($AudioOutput){'1'}else{'0'}
    $output=if($AudioOutput){"$gameRoot/artifacts/battle-menu-audio"}else{"$gameRoot/artifacts/battle-menus"}
    if($AfterArrival){$output+='-after-arrival'}
    if($OutputRoot){$output=[IO.Path]::GetFullPath($OutputRoot)}
    New-Item -ItemType Directory -Force $output | Out-Null
    $replayPath="$gameRoot/tests/battle_menu_replay.json"
    if($AfterArrival) {
        $replay=Get-Content -Raw $replayPath | ConvertFrom-Json
        foreach($event in $replay.events){if($event.frame -ge 55){$event.frame+=1445}}
        $replayPath="$output/replay.json"
        $replay | ConvertTo-Json -Depth 12 | Set-Content -Encoding UTF8 $replayPath
    }
    $rules=Get-Content -Raw "$gameRoot/config/scenes/outskirt_willie_battle_rules.json" | ConvertFrom-Json
    $rules.potion_count=1
    $rules.pokemon[0] | Add-Member -NotePropertyName hp -NotePropertyValue 30 -Force
    $rules.pokemon[0] | Add-Member -NotePropertyName held_item -NotePropertyValue Potion -Force
    $rules.pokemon[0].moves[0] | Add-Member -NotePropertyName current_pp -NotePropertyValue 2 -Force
    $rules | ConvertTo-Json -Depth 30 | Set-Content "$output/rules.json"
    foreach($screen in $frames.Keys) {
        if($OnlyScreen -and $OnlyScreen -ne $screen){continue}
        $options=@{}
        if($AudioOutput){$options.AudioOutput=$true}
        if($AfterArrival){$options.Arrival=$true}
        if($OnlyRenderer){$options.OnlyRenderer=$OnlyRenderer}
        if($OnlyAspect){$options.OnlyAspect=$OnlyAspect}
        if($RuntimeOnly){$options.RuntimeOnly=$true}
        if($EditorOnly){$options.EditorOnly=$true}
        & "$PSScriptRoot/Verify-Outskirt-Encounter.ps1" -Configuration RelWithDebInfo -BattleRules `
            -OnlyPhase resolving -SkipReport -CaptureWarmupTicks 40 -RulesOverride "$output/rules.json" `
            -ReplayOverride $replayPath -FrameOverride ($frames[$screen]+$(if($AfterArrival){1445}else{0})+$(if($AfterArrival -and $screen -eq 'returned'){210}else{0})) `
            -OutputOverride "$output/$screen" @options
        if($LASTEXITCODE -ne 0){throw "Battle menu capture failed: $screen"}
    }
    $verify=@("$PSScriptRoot/verify_battle_menus.py",$output)
    if($AudioOutput){$verify+='--audio-output'}
    if($OnlyScreen){$verify+=@('--screens',$OnlyScreen)}
    if($OnlyRenderer){$verify+=@('--apis',$OnlyRenderer)}
    if($OnlyAspect){$verify+=@('--aspects',$OnlyAspect)}
    if($RuntimeOnly){$verify+=@('--hosts','runtime')}
    if($EditorOnly){$verify+=@('--hosts','editor')}
    $ErrorActionPreference='Continue'
    try { & py -3.13 @verify; $verifyExit=$LASTEXITCODE }
    finally { $ErrorActionPreference='Stop' }
    if($verifyExit -ne 0){throw 'Battle-menu content qualification failed'}
} finally {
    $env:PHLOSION_FIELD_PROFILE_JSON=$priorProfile;$env:PHLOSION_FIELD_UI_ROOT=$priorUi
    $env:PHLOSION_FIELD_AUDIO_OUTPUT=$priorAudio
}
