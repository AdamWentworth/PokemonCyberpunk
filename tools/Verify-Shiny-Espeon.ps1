[CmdletBinding()]
param(
    [ValidateSet('Debug','RelWithDebInfo')][string]$Configuration = 'RelWithDebInfo',
    [string]$OutputDirectory = 'artifacts/espeon-shiny-seams/battle'
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$output = Join-Path $root $OutputDirectory
& py -3.13 (Join-Path $PSScriptRoot 'eeveelution_battle_fixtures.py') $root $output
if ($LASTEXITCODE -ne 0) { throw 'Could not prepare Espeon battle fixtures' }
$fixtures = Get-Content (Join-Path $output 'cases.json') -Raw | ConvertFrom-Json
$manifest = Get-Content (Join-Path $root 'config/assets/espeon_shiny_colosseum_package.json') -Raw | ConvertFrom-Json
$scene = Get-Content (Join-Path $root 'config/scenes/outskirt_battle_preview.json') -Raw | ConvertFrom-Json
$scene.actors[1].native_object = $manifest.object
$scene.actors[1].native_sha256 = (Get-FileHash (Join-Path $root $manifest.object) -Algorithm SHA256).Hash.ToLowerInvariant()
$scenePath = Join-Path $output 'shiny-scene.json'
$scene | ConvertTo-Json -Depth 30 | Set-Content $scenePath
Copy-Item (Join-Path $root "config/scenes/$($scene.confusion_camera)") (Join-Path $output $scene.confusion_camera) -Force
$idle = $fixtures | Where-Object name -eq 'espeon-gem-pulse'
& (Join-Path $PSScriptRoot 'Verify-Outskirt-Encounter.ps1') -Configuration $Configuration `
    -BattleRules -SkipReport -OnlyPhase resolving -SceneOverride $scenePath -RulesOverride $idle.rules `
    -ReplayOverride $idle.replay -FrameOverride 80 -OutputOverride (Join-Path $output 'idle')
foreach ($name in @('espeon-gem-pulse','espeon-attack-plant')) {
    $case = $fixtures | Where-Object name -eq $name
    & (Join-Path $PSScriptRoot 'Verify-Outskirt-Encounter.ps1') -Configuration $Configuration `
        -BattleRules -SkipReport -OnlyPhase resolving -RulesOverride $case.rules -ReplayOverride $case.replay `
        -SceneOverride $scenePath -FrameOverride $case.frame -OutputOverride (Join-Path $output $name)
}
& py -3.13 (Join-Path $PSScriptRoot 'verify_shiny_espeon_captures.py') --battle $output
if ($LASTEXITCODE -ne 0) { throw 'Shiny Espeon battle verification failed' }
