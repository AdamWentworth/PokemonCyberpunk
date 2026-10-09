$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../tools/CyberpunkContent.ps1')
function Check($Condition, [string]$Message) { if (-not $Condition) { throw $Message } }
$prior = [Environment]::GetEnvironmentVariables('Process')
$project = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../artifacts/path-contract/Games/My Game')).Replace('\','/')
$paths = Get-CyberpunkContentPaths -ProjectRoot $project -Configuration Release `
    -DepotRoot 'D:/Relocated Source' -BattleCastRoot 'D:/Relocated Cast' `
    -FieldUiRoot 'D:/Relocated UI' -ModelCatalogRoot 'D:/Relocated Models'
$plain = Get-CyberpunkBattleEnvironment -Paths $paths
$rules = Get-CyberpunkBattleEnvironment -Paths $paths -BattleRules
Check ($paths.Field -eq 'D:/Relocated Source/OutskirtStand/output/outskirt_battle_engine.glb') 'Depot override lost'
Check ($paths.CastRoot -eq 'D:/Relocated Cast' -and $paths.FieldUiRoot -eq 'D:/Relocated UI') 'Private roots ignored'
Check ($paths.ModelProbeRoot -eq 'D:/Relocated Models/probes') 'Catalog override lost'
Check ($plain.PHLOSION_BATTLE_POKEMON_PLUGIN -eq "$project/.phlosion/editor/Release/PokemonModelRuntime.dll") 'Plugin configuration/path differs'
Check ($plain.PHLOSION_BATTLE_WORLD_MATERIAL_PROFILE -eq 'config/render/world_materials.json') 'Project-relative material identity changed'
Check (-not $plain.ContainsKey('PHLOSION_BATTLE_RULES_PLUGIN')) 'Scripted preview unexpectedly enables rules'
Check ($rules.PHLOSION_BATTLE_RULES_PLUGIN -eq "$project/build/Release/CyberpunkBattleRules.dll") 'Wrong rules provider'
Check ($rules.PHLOSION_BATTLE_RULES_JSON -eq "$project/config/scenes/outskirt_willie_battle_rules.json") 'Wrong normal rules'
$rules.PHLOSION_BATTLE_RULES_JSON = 'custom-fixture.json'
Check ((Get-CyberpunkBattleEnvironment -Paths $paths -BattleRules).PHLOSION_BATTLE_RULES_JSON -ne 'custom-fixture.json') 'Override leaked into later launches'
foreach ($key in $plain.Keys) { Check ($plain[$key] -eq $rules[$key]) "Rules changed shared input $key" }
Push-Location $PSScriptRoot
try {
    $relative = Get-CyberpunkContentPaths -ProjectRoot '../' -DepotRoot './unpublished depot' `
        -BattleCastRoot './unpublished cast' -FieldUiRoot './unpublished UI' -ModelCatalogRoot './unpublished models'
    Check ($relative.DepotRoot -eq "$($PSScriptRoot.Replace('\','/'))/unpublished depot") 'Relative root ignored PowerShell location'
    Check ($relative.ModelProbeRoot -eq "$($PSScriptRoot.Replace('\','/'))/unpublished models/probes") 'Relative catalog probe path differs'
    Check ($relative.PluginDirectory.EndsWith('/.phlosion/editor/RelWithDebInfo')) 'Wrong default configuration'
} finally { Pop-Location }
$after = [Environment]::GetEnvironmentVariables('Process')
Check ($prior.Count -eq $after.Count) 'Path resolution mutated environment'
foreach ($key in $prior.Keys) { Check ($prior[$key] -eq $after[$key]) "Environment changed: $key" }
foreach ($file in @('Launch-Editor.ps1','Verify-Outskirt-Encounter.ps1')) {
    $tokens=$null; $issues=$null
    [void][Management.Automation.Language.Parser]::ParseFile((Join-Path $PSScriptRoot "../tools/$file"),[ref]$tokens,[ref]$issues)
    Check ($issues.Count -eq 0) "$file parse errors: $issues"
}
Write-Host 'PASS shared preview paths, alternate roots, rules opt-in, isolated overrides and environment preservation'
