[CmdletBinding()]
param(
    [ValidateSet('Debug','RelWithDebInfo')][string]$Configuration = 'RelWithDebInfo',
    [string]$OutputDirectory = 'artifacts/umbreon-dim-teal/battle'
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$output = Join-Path $root $OutputDirectory
& py -3.13 (Join-Path $PSScriptRoot 'umbreon_battle_fixtures.py') $root $output
if ($LASTEXITCODE -ne 0) { throw 'Could not prepare ring battle fixtures' }
$fixtures = Get-Content (Join-Path $output 'cases.json') -Raw | ConvertFrom-Json
$entry = $fixtures | Where-Object name -eq 'bite-entry'
$cases = @()
foreach ($variant in @('regular','shiny')) {
    $scene = Get-Content (Join-Path $root 'config/scenes/outskirt_battle_preview.json') -Raw | ConvertFrom-Json
    $manifestName = if ($variant -eq 'shiny') {'umbreon_shiny'} else {'umbreon'}
    $manifest = Get-Content (Join-Path $root "config/assets/${manifestName}_colosseum_package.json") -Raw | ConvertFrom-Json
    $scene.actors[0].native_object = $manifest.object
    $scene.actors[0].native_sha256 = (Get-FileHash (Join-Path $root $manifest.object) -Algorithm SHA256).Hash.ToLowerInvariant()
    $scenePath = Join-Path $output "$variant-scene.json"
    $scene | ConvertTo-Json -Depth 30 | Set-Content $scenePath
    Copy-Item (Join-Path $root "config/scenes/$($scene.confusion_camera)") (Join-Path $output $scene.confusion_camera) -Force
    foreach ($phase in @(@{Name='dim'; Delay=56}, @{Name='peak'; Delay=134})) {
        $name = "$variant-$($phase.Name)"
        & (Join-Path $PSScriptRoot 'Verify-Outskirt-Encounter.ps1') -Configuration $Configuration `
            -BattleRules -SkipReport -OnlyPhase resolving -RulesOverride $entry.rules -ReplayOverride $entry.replay `
            -SceneOverride $scenePath -FrameOverride (54+$phase.Delay) -OutputOverride (Join-Path $output $name)
        $cases += @{ name=$name; delay=$phase.Delay; model=$manifest.object; seconds=($phase.Delay-56)/60.0 }
    }
}
$cases | ConvertTo-Json -Depth 5 | Set-Content (Join-Path $output 'ring-cases.json')
& py -3.13 (Join-Path $PSScriptRoot 'verify_umbreon_ring_captures.py') --battle $output
if ($LASTEXITCODE -ne 0) { throw 'Umbreon ring battle validation failed' }
