$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../tools/CyberpunkContent.ps1')
function Check($Condition, [string]$Message) { if (-not $Condition) { throw $Message } }
foreach ($recorded in @('D:\ProjectData\Research\PokemonColosseum\BattleHud\vanilla\Start.dol', 'D:/ProjectData/Research/Pokemon/colosseum/BattleHud/vanilla/Start.dol', 'D:/Projects/Research/Pokemon/colosseum/BattleHud/vanilla/Start.dol')) {
    $resolved = Resolve-CyberpunkProvenancePath $recorded 'D:/Relocated Source'
    Check ($resolved.Replace('\','/') -eq 'D:/Relocated Source/BattleHud/vanilla/Start.dol') 'Frozen provenance path ignored the relocated depot'
}
$unrelated = 'D:/ProjectData/Research/PokemonColosseum-copy/source.bin'
Check ((Resolve-CyberpunkProvenancePath $unrelated 'D:/Relocated Source') -eq $unrelated) 'Provenance remapping crossed a directory boundary'
$prior = [Environment]::GetEnvironmentVariables('Process')
$project = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../artifacts/path-contract/Games/My Game')).Replace('\','/')
$paths = Get-CyberpunkContentPaths -ProjectRoot $project -Configuration Release `
    -DepotRoot 'D:/Relocated Source' -BattleCastRoot 'D:/Relocated Cast' `
    -FieldUiRoot 'D:/Relocated UI' -ModelCatalogRoot 'D:/Relocated Models' -VfxLibraryRoot 'D:/Pinned Effects'
$defaultPaths = Get-CyberpunkContentPaths -ProjectRoot $project
Check ($defaultPaths.DepotRoot -eq "$project/.phlosion/colosseum-runtime/v1") 'Normal launch reaches into research instead of prepared game content'
$plain = Get-CyberpunkBattleEnvironment -Paths $paths
$rules = Get-CyberpunkBattleEnvironment -Paths $paths -BattleRules
Check ($paths.Field -eq 'D:/Relocated Source/OutskirtStand/output/outskirt_battle_engine.glb') 'Depot override lost'
Check ($paths.CastRoot -eq 'D:/Relocated Cast' -and $paths.FieldUiRoot -eq 'D:/Relocated UI') 'Private roots ignored'
Check ($paths.ModelProbeRoot -eq 'D:/Relocated Models/probes') 'Catalog override lost'
Check ($plain.PHLOSION_BATTLE_POKEMON_PLUGIN -eq "$project/.phlosion/editor/Release/PokemonModelRuntime.dll") 'Plugin configuration/path differs'
Check ($plain.PHLOSION_BATTLE_WORLD_MATERIAL_PROFILE -eq 'config/render/world_materials.json') 'Project-relative material identity changed'
Check ($plain.PHLOSION_VFX_LIBRARY_ROOT -eq 'D:/Pinned Effects') 'VFX library override lost'
Check (-not $plain.ContainsKey('PHLOSION_BATTLE_RULES_PLUGIN')) 'Scripted preview unexpectedly enables rules'
Check ($rules.PHLOSION_BATTLE_RULES_PLUGIN -eq "$project/build/Release/CyberpunkBattleRules.dll") 'Wrong rules provider'
Check ($rules.PHLOSION_BATTLE_RULES_JSON -eq "$project/config/scenes/outskirt_willie_battle_rules.json") 'Wrong normal rules'
$rules.PHLOSION_BATTLE_RULES_JSON = 'custom-fixture.json'
Check ((Get-CyberpunkBattleEnvironment -Paths $paths -BattleRules).PHLOSION_BATTLE_RULES_JSON -ne 'custom-fixture.json') 'Override leaked into later launches'
Check ($null -eq $plain.PHLOSION_OUTDOOR_PROFILE_JSON) 'Recovered content paths inherited an authored environment profile'
$blockout = Get-CyberpunkContentPaths -ProjectRoot $project -BlockoutRoot 'D:/Authored Blockout'
$blockoutInputs = Get-CyberpunkBattleEnvironment -Paths $blockout -BattleRules
Check ($blockoutInputs.PHLOSION_OUTSKIRT_ENVIRONMENT_GLB -eq $blockoutInputs.PHLOSION_OUTSKIRT_BATTLE_GLB) 'Field/battle blockout geometry diverged'
Check ($blockoutInputs.PHLOSION_OUTDOOR_PROFILE_JSON -eq 'D:/Authored Blockout/profile.json') 'Missing authored environment profile'
Check ($blockoutInputs.PHLOSION_OUTSKIRT_ENCOUNTER_JSON -eq 'D:/Authored Blockout/encounter.json') 'Blockout collision/spawn input missing'
foreach ($key in $plain.Keys) { Check ($plain[$key] -eq $rules[$key]) "Rules changed shared input $key" }
Push-Location $PSScriptRoot
try {
    $relative = Get-CyberpunkContentPaths -ProjectRoot '../' -DepotRoot './unpublished depot' `
        -BattleCastRoot './unpublished cast' -FieldUiRoot './unpublished UI' -ModelCatalogRoot './unpublished models' `
        -VfxLibraryRoot './pinned effects'
    Check ($relative.DepotRoot -eq "$($PSScriptRoot.Replace('\','/'))/unpublished depot") 'Relative root ignored PowerShell location'
    Check ($relative.ModelProbeRoot -eq "$($PSScriptRoot.Replace('\','/'))/unpublished models/probes") 'Relative catalog probe path differs'
    Check ($relative.VfxLibraryRoot -eq "$($PSScriptRoot.Replace('\','/'))/pinned effects") 'Relative VFX library ignored PowerShell location'
    Check ($relative.PluginDirectory.EndsWith('/.phlosion/editor/RelWithDebInfo')) 'Wrong default configuration'
} finally { Pop-Location }
$after = [Environment]::GetEnvironmentVariables('Process')
Check ($prior.Count -eq $after.Count) 'Path resolution mutated environment'
foreach ($key in $prior.Keys) { Check ($prior[$key] -eq $after[$key]) "Environment changed: $key" }
foreach ($file in @('Launch-Editor.ps1','Verify-Colosseum-Sources.ps1','Launch-Colosseum-Outskirt.ps1','Launch-Outskirt-Station.ps1','Verify-Outskirt-Encounter.ps1','Launch-Outskirt-Blockout.ps1','Prepare-Outskirt-Blockout.ps1','Verify-SkyWeather.ps1')) {
    $tokens=$null; $issues=$null
    [void][Management.Automation.Language.Parser]::ParseFile((Join-Path $PSScriptRoot "../tools/$file"),[ref]$tokens,[ref]$issues)
    Check ($issues.Count -eq 0) "$file parse errors: $issues"
}
Write-Host 'PASS shared preview paths, alternate roots, rules opt-in, isolated overrides and environment preservation'
