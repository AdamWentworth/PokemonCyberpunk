# Private publication layout and its existing runtime environment contract.
# Resolve paths without touching the filesystem; launch/capture entry points own
# validation and staging, so this also works before a publication is installed.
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
        RulesConfig = Join-Path $projectPath 'config/scenes/outskirt_willie_battle_rules.json'
        Field = Join-Path $depotPath 'OutskirtStand/output/outskirt_battle_engine.glb'
        Outdoor = Join-Path $depotPath 'OutskirtStand/output/outskirt_outdoor_engine.glb'
        Wes = Join-Path $depotPath 'Wes/jacket/output/wes_field_controller_loops.glb'
        Hud = Join-Path $depotPath 'BattleHud/previews/fight_common-menu_048.png'
        PortraitFrame = Join-Path $depotPath 'BattleHud/vanilla/menu001_upright.png'
        StatusDetails = Join-Path $depotPath 'BattleHud/vanilla/menu003_upright.png'
        CommandFrame = Join-Path $depotPath 'BattleHud/vanilla/menu_009_upright.png'
        MoveType = Join-Path $depotPath 'BattleHud/vanilla/menu005_upright.png'
        CommandFont = Join-Path $depotPath 'BattleHud/retail_fonts/font1/font1_ascii.png'
        CommandFontManifest = Join-Path $depotPath 'BattleHud/retail_fonts/font1/manifest.json'
        MoveFont = Join-Path $depotPath 'BattleHud/retail_fonts/font3/font3_ascii.png'
        MoveFontManifest = Join-Path $depotPath 'BattleHud/retail_fonts/font3/manifest.json'
        MessageFont = Join-Path $depotPath 'BattleHud/retail_fonts/font0/font0_ascii.png'
        MessageFontManifest = Join-Path $depotPath 'BattleHud/retail_fonts/font0/manifest.json'
        Portraits = Join-Path $depotPath 'BattleHud/colosseum_faces'
        PortraitManifest = Join-Path $depotPath 'BattleHud/colosseum_faces/manifest.json'
        Font = Join-Path $depotPath 'BattleHud/status_reference_font/status_reference_ascii.png'
        FontManifest = Join-Path $depotPath 'BattleHud/status_reference_font/manifest.json'
        CastRoot = FullPath $BattleCastRoot
        GcCastRoot = Join-Path $depotPath 'BattleCast'
        CastScene = Join-Path $projectPath 'config/scenes/outskirt_battle_preview.json'
        EncounterScene = Join-Path $projectPath 'config/scenes/outskirt_overworld_preview.json'
        StoryScene = Join-Path $projectPath 'config/scenes/outskirt_story.json'
        StoryRoot = Join-Path $depotPath 'OutskirtOpening'
        InteriorScene = Join-Path $projectPath 'config/scenes/outskirt_interior.json'
        InteriorRoot = Join-Path $depotPath 'OutskirtInterior'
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
    $bindings = @{
        PHLOSION_OUTSKIRT_ENVIRONMENT_GLB = 'Outdoor'
        PHLOSION_OUTSKIRT_BATTLE_GLB = 'Field'
        PHLOSION_OUTSKIRT_WES_GLB = 'Wes'
        PHLOSION_OUTSKIRT_ENCOUNTER_JSON = 'EncounterScene'
        PHLOSION_BATTLE_SCENE_JSON = 'CastScene'
        PHLOSION_BATTLE_CAST_ROOT = 'CastRoot'
        PHLOSION_BATTLE_POKEMON_ROOT = 'ProjectRoot'
        PHLOSION_BATTLE_HUD_PNG = 'Hud'
        PHLOSION_BATTLE_PORTRAIT_FRAME_PNG = 'PortraitFrame'
        PHLOSION_BATTLE_STATUS_DETAILS_PNG = 'StatusDetails'
        PHLOSION_BATTLE_PORTRAIT_DIR = 'Portraits'
        PHLOSION_BATTLE_FONT_PNG = 'Font'
        PHLOSION_BATTLE_COMMAND_FRAME_PNG = 'CommandFrame'
        PHLOSION_BATTLE_COMMAND_FONT_PNG = 'CommandFont'
        PHLOSION_BATTLE_MOVE_FONT_PNG = 'MoveFont'
        PHLOSION_BATTLE_MESSAGE_FONT_PNG = 'MessageFont'
        PHLOSION_BATTLE_MOVE_TYPE_PNG = 'MoveType'
        PHLOSION_BATTLE_VFX_PLUGIN = 'GamePlugin'
        PHLOSION_VFX_LIBRARY_ROOT = 'VfxLibraryRoot'
    }
    if ($BattleRules) {
        $bindings.PHLOSION_BATTLE_RULES_PLUGIN = 'RulesPlugin'
        $bindings.PHLOSION_BATTLE_RULES_JSON = 'RulesConfig'
    }
    $inputs = @{}
    foreach ($name in $bindings.Keys) { $inputs[$name] = $Paths[$bindings[$name]] }
    $inputs.PHLOSION_BATTLE_POKEMON_PLUGIN = "$($Paths.PluginDirectory)/PokemonModelRuntime.dll"
    $inputs.PHLOSION_BATTLE_WORLD_MATERIAL_PROFILE = 'config/render/world_materials.json'
    $inputs.PHLOSION_OUTDOOR_PROFILE_JSON = if ($Paths.ContainsKey('OutdoorProfile')) { $Paths.OutdoorProfile } else { $null }
    return $inputs
}
