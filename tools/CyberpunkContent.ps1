# Private publication layout and its existing runtime environment contract.
# Resolve paths without reading the assets; launch/capture entry points own
# validation and staging, so this also works before a publication is installed.
$script:CyberpunkEditorContentPaths = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'editor_content_paths.json') -Raw |
    ConvertFrom-Json

function Resolve-CyberpunkProvenancePath {
    param([Parameter(Mandatory)][string]$Path, [Parameter(Mandatory)][string]$DepotRoot)
    # Resolve frozen publication paths at read time; retain their original hashes.
    $normalized = $Path.Replace('\','/')
    foreach ($root in @('D:/ProjectData/Research/PokemonColosseum', 'D:/ProjectData/Research/Pokemon/Colosseum', 'D:/Projects/Research/Pokemon/Colosseum')) {
        if ($normalized.Equals($root, [StringComparison]::OrdinalIgnoreCase)) { return $DepotRoot }
        if ($normalized.StartsWith($root + '/', [StringComparison]::OrdinalIgnoreCase)) {
            return Join-Path $DepotRoot $normalized.Substring($root.Length + 1)
        }
    }
    return $Path
}

function Get-CyberpunkContentPaths {
    param(
        [Parameter(Mandatory)][string]$ProjectRoot,
        [ValidateSet('Debug','RelWithDebInfo','Release')][string]$Configuration = 'RelWithDebInfo',
        [string]$DepotRoot,
        [string]$BattleCastRoot = 'D:/ProjectData/Games/PokemonCyberpunk/BattlePreview',
        [string]$FieldUiRoot = 'D:/ProjectData/Games/PokemonCyberpunk/FieldMenus',
        [string]$BlockoutRoot,
        [string]$VfxLibraryRoot,
        [string]$ModelCatalogRoot = $(if ($env:PHLOSION_POKEMON_CATALOG_ROOT) { $env:PHLOSION_POKEMON_CATALOG_ROOT } else { 'D:/ProjectData/Phlosion/PokemonModels/cooked' })
    )
    # Use PowerShell's location, which can differ from the process working
    # directory after Set-Location. Publications need not exist yet.
    function FullPath([string]$Path) {
        $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Path)
    }
    $projectPath = FullPath $ProjectRoot
    if (-not $DepotRoot) { $DepotRoot = Join-Path $projectPath '.phlosion/colosseum-runtime/v1' }
    if (-not $VfxLibraryRoot) { $VfxLibraryRoot = Join-Path $projectPath '../../VFX/VFXLibrary' }
    $depotPath = FullPath $DepotRoot
    $paths = @{
        ProjectRoot = $projectPath
        DepotRoot = $depotPath
        FieldUiRoot = FullPath $FieldUiRoot
        ModelCatalogRoot = FullPath $ModelCatalogRoot
        ModelProbeRoot = Join-Path $ModelCatalogRoot 'probes'
        EngineRoot = [IO.Path]::GetFullPath((Join-Path $projectPath '../../Phlosion/PhlosionEngine'))
        VfxLibraryRoot = FullPath $VfxLibraryRoot
        PluginDirectory = Join-Path $projectPath ".phlosion/editor/$Configuration"
        GamePlugin = Join-Path $projectPath "build/$Configuration/CyberpunkBattleVfx.dll"
        RulesPlugin = Join-Path $projectPath "build/$Configuration/CyberpunkBattleRules.dll"
        CastRoot = FullPath $BattleCastRoot
    }
    foreach ($entry in $script:CyberpunkEditorContentPaths.project.PSObject.Properties) {
        $paths[$entry.Name] = Join-Path $projectPath $entry.Value
    }
    foreach ($entry in $script:CyberpunkEditorContentPaths.depot.PSObject.Properties) {
        $paths[$entry.Name] = Join-Path $depotPath $entry.Value
    }
    if ($BlockoutRoot) {
        $paths.Field = Join-Path $BlockoutRoot 'station.glb'
        $paths.Outdoor = $paths.Field
        $paths.EncounterScene = Join-Path $BlockoutRoot 'encounter.json'
        $paths.OutdoorProfile = Join-Path $BlockoutRoot 'profile.json'
    }
    foreach ($key in @($paths.Keys)) { $paths[$key] = (FullPath $paths[$key]).Replace('\','/') }
    return $paths
}

function Get-CyberpunkBattleEnvironment {
    param([Parameter(Mandatory)][hashtable]$Paths, [switch]$BattleRules)
    $inputs = @{}
    foreach ($entry in $script:CyberpunkEditorContentPaths.battle.PSObject.Properties) {
        $inputs[$entry.Name] = $Paths[$entry.Value]
    }
    if ($BattleRules) {
        $inputs.PHLOSION_BATTLE_RULES_PLUGIN = $Paths.RulesPlugin
        $inputs.PHLOSION_BATTLE_RULES_JSON = $Paths.RulesConfig
    }
    $inputs.PHLOSION_BATTLE_POKEMON_PLUGIN = "$($Paths.PluginDirectory)/PokemonModelRuntime.dll"
    $inputs.PHLOSION_BATTLE_WORLD_MATERIAL_PROFILE = 'config/render/world_materials.json'
    $inputs.PHLOSION_OUTDOOR_PROFILE_JSON = if ($Paths.ContainsKey('OutdoorProfile')) { $Paths.OutdoorProfile } else { $null }
    return $inputs
}
