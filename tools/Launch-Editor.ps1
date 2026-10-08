[CmdletBinding()]
param(
    [ValidateSet('opengl', 'vulkan', 'd3d12')]
    [string]$Renderer = 'opengl',
    [ValidateSet('Debug', 'RelWithDebInfo', 'Release')]
    [string]$Configuration = 'RelWithDebInfo',
    [ValidateSet('16:9', '21:9')]
    [string]$GameAspect = '16:9',
    [string]$DepotRoot = 'D:/ProjectData/Research/PokemonColosseum',
    [string]$FieldUiRoot = 'D:/ProjectData/Games/PokemonCyberpunk/FieldMenus',
    [string]$ModelCatalogRoot = $(if ($env:PHLOSION_POKEMON_CATALOG_ROOT) { $env:PHLOSION_POKEMON_CATALOG_ROOT } else { 'D:/ProjectData/Phlosion/PokemonModels/cooked' }),
    [switch]$Probe,
    [switch]$SkipBuild,
    [switch]$SkipOpening,
    [switch]$Detached
)

$ErrorActionPreference = 'Stop'
function Copy-StagedFile([string]$Source, [string]$Destination) {
    if ((Test-Path -LiteralPath $Destination -PathType Leaf) -and
        (Get-FileHash -LiteralPath $Source).Hash -eq
        (Get-FileHash -LiteralPath $Destination).Hash) { return }
    try {
        Copy-Item -LiteralPath $Source -Destination $Destination -Force
    } catch {
        throw "Could not update staged editor input $Destination. Close the running Phlosion Editor and retry. $($_.Exception.Message)"
    }
}
$projectRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
& (Join-Path $PSScriptRoot 'Attach-Pokemon-Catalog.ps1') -CatalogRoot $ModelCatalogRoot
$engineRoot = (Resolve-Path -LiteralPath (Join-Path $projectRoot '../../Phlosion/PhlosionEngine')).Path
$vfxLibraryRoot = (Resolve-Path -LiteralPath (Join-Path $projectRoot '../../VFX/VFXLibrary')).Path
$depotRoot = (Resolve-Path -LiteralPath $DepotRoot).Path
$engineBuild = Join-Path $engineRoot 'build-presentation'
$engineBin = Join-Path $engineBuild $Configuration
$gameBuild = Join-Path $projectRoot 'build'
$modelProbeRoot = Join-Path (Resolve-Path -LiteralPath $ModelCatalogRoot).Path 'probes'
$project = Join-Path $projectRoot 'phlosion.project.json'
$editor = Join-Path $engineBin 'PhlosionEditor.exe'
$editorPlugin = Join-Path $gameBuild "$Configuration/CyberpunkEditorPlugin.dll"
$modelPreviewPlugin = Join-Path $gameBuild "$Configuration/PokemonModelPreviewPlugin.dll"
$modelRuntimePlugin = Join-Path $gameBuild "$Configuration/PokemonModelRuntime.dll"
$worldMaterialProfile = Join-Path $projectRoot 'config/render/world_materials.json'
$worldMaterialShaders = Join-Path $projectRoot '.phlosion/materials/world'
$gamePlugin = Join-Path $gameBuild "$Configuration/CyberpunkBattleVfx.dll"
$rulesPlugin = Join-Path $gameBuild "$Configuration/CyberpunkBattleRules.dll"
$rulesConfig = Join-Path $projectRoot 'config/scenes/outskirt_willie_battle_rules.json'
$field = Join-Path $depotRoot 'OutskirtStand/output/outskirt_battle_engine.glb'
$outdoor = Join-Path $depotRoot 'OutskirtStand/output/outskirt_outdoor_engine.glb'
$wes = Join-Path $depotRoot 'Wes/jacket/output/wes_field_controller_loops.glb'
$hud = Join-Path $depotRoot 'BattleHud/previews/fight_common-menu_048.png'
$portraitFrame = Join-Path $depotRoot 'BattleHud/vanilla/menu001_upright.png'
$statusDetails = Join-Path $depotRoot 'BattleHud/vanilla/menu003_upright.png'
$commandFrame = Join-Path $depotRoot 'BattleHud/vanilla/menu_009_upright.png'
$moveType = Join-Path $depotRoot 'BattleHud/vanilla/menu005_upright.png'
$commandFont = Join-Path $depotRoot 'BattleHud/retail_fonts/font1/font1_ascii.png'
$commandFontManifest = Join-Path $depotRoot 'BattleHud/retail_fonts/font1/manifest.json'
$moveFont = Join-Path $depotRoot 'BattleHud/retail_fonts/font3/font3_ascii.png'
$moveFontManifest = Join-Path $depotRoot 'BattleHud/retail_fonts/font3/manifest.json'
$messageFont = Join-Path $depotRoot 'BattleHud/retail_fonts/font0/font0_ascii.png'
$messageFontManifest = Join-Path $depotRoot 'BattleHud/retail_fonts/font0/manifest.json'
$portraits = Join-Path $depotRoot 'BattleHud/colosseum_faces'
$portraitManifest = Join-Path $portraits 'manifest.json'
$font = Join-Path $depotRoot 'BattleHud/status_reference_font/status_reference_ascii.png'
$fontManifest = Join-Path $depotRoot 'BattleHud/status_reference_font/manifest.json'
$castRoot = 'D:/ProjectData/Games/PokemonCyberpunk/BattlePreview'
$gcCastRoot = Join-Path $depotRoot 'BattleCast'
$castScene = Join-Path $projectRoot 'config/scenes/outskirt_battle_preview.json'
$encounterScene = Join-Path $projectRoot 'config/scenes/outskirt_overworld_preview.json'
$storyScene = Join-Path $projectRoot 'config/scenes/outskirt_story.json'
$storyRoot = Join-Path $depotRoot 'OutskirtOpening'
$interiorScene = Join-Path $projectRoot 'config/scenes/outskirt_interior.json'
$interiorRoot = Join-Path $depotRoot 'OutskirtInterior'
if (-not $SkipOpening -and -not (Test-Path -LiteralPath (Join-Path $interiorRoot 'interior.json'))) {
    throw 'Missing Outskirt interior package. See docs/OUTSKIRT_INTERIOR.md for recovery, or use -SkipOpening for the isolated fixture.'
}
if (-not $SkipOpening -and (-not (Test-Path -LiteralPath (Join-Path $storyRoot 'dialogue.json')) -or
    -not (Test-Path -LiteralPath (Join-Path $storyRoot 'camera_return.json')))) {
    throw 'Missing Outskirt opening package. See docs/NARRATIVE.md for recovery, or use -SkipOpening.'
}

foreach ($path in @($project, $field, $outdoor, $wes, $hud, $portraitFrame, $statusDetails, $commandFrame, $moveType, $commandFont, $commandFontManifest, $moveFont, $moveFontManifest, $messageFont, $messageFontManifest, $font, $fontManifest,
        $castScene, (Join-Path $projectRoot 'config/scenes/outskirt_confusion_camera.json'),
        $encounterScene, $rulesConfig,
        (Join-Path $vfxLibraryRoot 'effects/colosseum/bite/attack.vfx.json'),
        (Join-Path $vfxLibraryRoot 'effects/colosseum/bite/damage.vfx.json'),
        (Join-Path $vfxLibraryRoot 'effects/colosseum/confusion/attack-3d.vfx.json'),
        (Join-Path $vfxLibraryRoot 'effects/colosseum/confusion/damage.vfx.json'))) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing project input: $path" }
}
$fieldManifestPath = Join-Path $FieldUiRoot 'field_ui.json'
if (-not (Test-Path -LiteralPath $fieldManifestPath -PathType Leaf)) {
    throw "Missing restored field-menu package: $fieldManifestPath. See docs/FIELD_MENUS.md."
}
$fieldManifest = Get-Content -LiteralPath $fieldManifestPath -Raw | ConvertFrom-Json
if ($fieldManifest.schema -ne 'cyberpunk-field-ui-v1' -or
    $fieldManifest.source_sha1 -ne '870e8b9693ca780782d80f22a6a4572d8ba9458f') {
    throw 'Unexpected field-menu source package'
}
foreach ($entry in $fieldManifest.textures.PSObject.Properties.Value) {
    if ([IO.Path]::GetFileName([string]$entry.file) -ne [string]$entry.file -or
        (Get-FileHash -LiteralPath (Join-Path $FieldUiRoot $entry.file) -Algorithm SHA256).Hash.ToLowerInvariant() -ne $entry.sha256) {
        throw "Field-menu texture differs from its publication: $($entry.file)"
    }
}
$fieldAudio = Get-Content -LiteralPath (Join-Path $FieldUiRoot 'audio/manifest.json') -Raw | ConvertFrom-Json
$worldMapRoot = Join-Path $FieldUiRoot 'world-map'
$worldMap = Get-Content -LiteralPath (Join-Path $worldMapRoot 'manifest.json') -Raw | ConvertFrom-Json
if ($worldMap.schema -ne 'cyberpunk-world-map-v2' -or $worldMap.source_sha1 -ne $fieldManifest.source_sha1 -or
    $worldMap.source_sha256 -ne '199a6284bc7f7f4eb53855f88ba7058d195dd4c3af23d38c2fc55cd0290315ee') {
    throw 'Unexpected world-map publication; see docs/WORLD_MAP.md'
}
foreach ($name in @('menu_039','menu_038','mapsnap000')) {
    $entry = $worldMap.textures.$name
    if (-not $entry -or [IO.Path]::GetFileName([string]$entry.file) -ne [string]$entry.file -or
        (Get-FileHash -LiteralPath (Join-Path $worldMapRoot $entry.file) -Algorithm SHA256).Hash.ToLowerInvariant() -ne $entry.sha256) {
        throw "World-map texture differs from its publication: $name"
    }
}
if ($fieldAudio.schema -ne 'cyberpunk-field-audio-v1' -or $fieldAudio.source_sha1 -ne $fieldManifest.source_sha1) {
    throw 'Field-menu audio differs from its source publication'
}
foreach ($cue in @('open','move','confirm','cancel','close','pda-open')) {
    $entry = $fieldAudio.cues.$cue
    if (-not $entry -or [IO.Path]::GetFileName([string]$entry.file) -ne [string]$entry.file -or
        (Get-FileHash -LiteralPath (Join-Path $FieldUiRoot "audio/$($entry.file)") -Algorithm SHA256).Hash.ToLowerInvariant() -ne $entry.sha256) {
        throw "Invalid recovered field-menu sound: $cue"
    }
}
$fieldDevice = Get-Content -LiteralPath (Join-Path $FieldUiRoot 'device/manifest.json') -Raw | ConvertFrom-Json
if ($fieldDevice.schema -ne 'cyberpunk-pda-device-v1' -or $fieldDevice.fps -ne 30 -or
    $fieldDevice.source_sha256 -ne 'f8e50ad88a0e20d7bdb3a7d67eb5adc4cda3f8fed745234922e9d8d6c5ae366b' -or
    @($fieldDevice.frames).Count -ne 30 -or @($fieldDevice.atlases).Count -ne 3) {
    throw 'Unexpected recovered PDA device animation'
}
foreach ($entry in $fieldDevice.atlases) {
    if ([IO.Path]::GetFileName([string]$entry.file) -ne [string]$entry.file -or
        (Get-FileHash -LiteralPath (Join-Path $FieldUiRoot "device/$($entry.file)") -Algorithm SHA256).Hash.ToLowerInvariant() -ne $entry.sha256) {
        throw 'PDA device atlas provenance differs'
    }
}
$fieldCursor = Get-Content -LiteralPath (Join-Path $FieldUiRoot 'cursor/manifest.json') -Raw | ConvertFrom-Json
if ($fieldCursor.schema -ne 'cyberpunk-pda-cursor-v1' -or $fieldCursor.source_sha1 -ne $fieldManifest.source_sha1 -or
    $fieldCursor.frames -ne 720 -or $fieldCursor.cell -ne 48 -or $fieldCursor.columns -ne 36 -or @($fieldCursor.rings).Count -ne 3) {
    throw 'Unexpected recovered PDA cursor'
}
foreach ($entry in $fieldCursor.rings) {
    if ([IO.Path]::GetFileName([string]$entry.file) -ne [string]$entry.file -or
        (Get-FileHash -LiteralPath (Join-Path $FieldUiRoot "cursor/$($entry.file)") -Algorithm SHA256).Hash.ToLowerInvariant() -ne $entry.sha256) {
        throw 'PDA cursor atlas provenance differs'
    }
}
$fieldFont = Get-Content -LiteralPath (Join-Path $FieldUiRoot 'font/manifest.json') -Raw | ConvertFrom-Json
if ($fieldFont.source_sha1 -ne $fieldManifest.source_sha1 -or $fieldFont.font_id -ne 1 -or
    (Get-FileHash -LiteralPath (Join-Path $FieldUiRoot 'font/font1_ascii.png') -Algorithm SHA256).Hash.ToLowerInvariant() -ne $fieldFont.atlas_sha256) {
    throw 'Field-menu font differs from its source publication'
}
$summaryFont = Get-Content -LiteralPath (Join-Path $FieldUiRoot 'font3/manifest.json') -Raw | ConvertFrom-Json
if ($summaryFont.source_sha1 -ne $fieldManifest.source_sha1 -or $summaryFont.font_id -ne 3 -or
    (Get-FileHash -LiteralPath (Join-Path $FieldUiRoot 'font3/font3_ascii.png') -Algorithm SHA256).Hash.ToLowerInvariant() -ne $summaryFont.atlas_sha256) {
    throw 'Summary font differs from its source publication'
}
if (-not $SkipOpening) {
    $storyFont = Get-Content -LiteralPath (Join-Path $FieldUiRoot 'font0/manifest.json') -Raw | ConvertFrom-Json
    if ($storyFont.source_sha1 -ne $fieldManifest.source_sha1 -or $storyFont.font_id -ne 0 -or
        -not $storyFont.glyphs.'8241' -or
        (Get-FileHash -LiteralPath (Join-Path $FieldUiRoot 'font0/font0_ascii.png') -Algorithm SHA256).Hash.ToLowerInvariant() -ne $storyFont.atlas_sha256) {
        throw 'Story message font/speaker glyph differs from its recovered publication'
    }
}
if (-not (Test-Path -LiteralPath $portraitManifest -PathType Leaf)) {
    throw "Missing Colosseum battle portrait manifest: $portraitManifest"
}
$faceManifest = Get-Content -LiteralPath $portraitManifest -Raw | ConvertFrom-Json
$fontRecord = Get-Content -LiteralPath $fontManifest -Raw | ConvertFrom-Json
$commandFontRecord = Get-Content -LiteralPath $commandFontManifest -Raw | ConvertFrom-Json
$moveFontRecord = Get-Content -LiteralPath $moveFontManifest -Raw | ConvertFrom-Json
$messageFontRecord = Get-Content -LiteralPath $messageFontManifest -Raw | ConvertFrom-Json
if ((Get-FileHash -Algorithm SHA256 -LiteralPath $moveType).Hash -ne
        '39E82E3672456D2A942B740B4C6EB2436F05FFD921A6AF18E7275B7D93C58CCC' -or
    (Get-FileHash -Algorithm SHA256 -LiteralPath $commandFrame).Hash -ne
        '7FCCE6CE8A59AF63D2468F580AB82AE392DCD5D4364069DFB7A01FC312DCCC51' -or
    $commandFontRecord.font_id -ne 1 -or
    $moveFontRecord.font_id -ne 3 -or
    [string]$commandFontRecord.source_sha1 -ne '870e8b9693ca780782d80f22a6a4572d8ba9458f' -or
    [string]$moveFontRecord.source_sha1 -ne [string]$commandFontRecord.source_sha1 -or
    (Get-FileHash -Algorithm SHA1 -LiteralPath $commandFontRecord.source).Hash.ToLowerInvariant() -ne
        [string]$commandFontRecord.source_sha1 -or
    [string]$commandFontRecord.source_rel_sha256 -ne '0c89e679305f5e84eff3c774b542120c727ff350a0841cfc516235b3556df69e' -or
    (Get-FileHash -Algorithm SHA256 -LiteralPath $commandFontRecord.source_rel).Hash.ToLowerInvariant() -ne
        [string]$commandFontRecord.source_rel_sha256 -or
    (Get-FileHash -Algorithm SHA256 -LiteralPath $commandFont).Hash.ToLowerInvariant() -ne
        [string]$commandFontRecord.atlas_sha256 -or
    @($commandFontRecord.advances_ascii).Count -ne 96) {
    throw "Colosseum command art/font provenance differs: $commandFrame, $commandFontManifest"
}
if ((Get-FileHash -Algorithm SHA256 -LiteralPath $moveFont).Hash.ToLowerInvariant() -ne
        [string]$moveFontRecord.atlas_sha256 -or
    @($moveFontRecord.advances_ascii).Count -ne 96) {
    throw "Colosseum move font provenance differs: $moveFontManifest"
}
if ((Get-FileHash -Algorithm SHA256 -LiteralPath $messageFont).Hash.ToLowerInvariant() -ne
        [string]$messageFontRecord.atlas_sha256 -or
    [int]$messageFontRecord.font_id -ne 0 -or
    @($messageFontRecord.advances_ascii).Count -ne 96) {
    throw "Colosseum message font provenance differs: $messageFontManifest"
}
if ($fontRecord.original_ipl_font -ne $false -or
    (Get-FileHash -Algorithm SHA256 -LiteralPath $font).Hash.ToLowerInvariant() -ne
        [string]$fontRecord.atlas_sha256 -or
    (Get-FileHash -Algorithm SHA256 -LiteralPath $fontRecord.source).Hash.ToLowerInvariant() -ne
        [string]$fontRecord.source_sha256 -or
    @($fontRecord.sources).Count -lt 4 -or
    [string]$fontRecord.gender_glyphs.male -ne '{' -or
    [string]$fontRecord.gender_glyphs.female -ne '}' -or
    @('POOCHYENA17/8'.ToCharArray() | Where-Object {
        -not ([string]$fontRecord.reference_glyphs).Contains([string]$_)
    }).Count -gt 0) {
    throw "GameCube battle font provenance differs: $fontManifest"
}
foreach ($sourceRecord in $fontRecord.sources) {
    if (-not (Test-Path -LiteralPath $sourceRecord.path -PathType Leaf) -or
        (Get-FileHash -Algorithm SHA256 -LiteralPath $sourceRecord.path).Hash.ToLowerInvariant() -ne
            [string]$sourceRecord.sha256) {
        throw "GameCube battle font source differs: $($sourceRecord.path)"
    }
}
if ($faceManifest.archive_sha256 -ne
    'cdbee0b3dc2348e62b10a3482547ac1234d85b4b8800c749baf351f1471b9e50') {
    throw "Unexpected Colosseum portrait archive: $portraitManifest"
}
$faceMembers = @{ umbreon = 'face197'; espeon = 'face196';
    zigzagoon = 'face288'; poochyena = 'face286' }
foreach ($species in @('umbreon', 'espeon', 'zigzagoon', 'poochyena')) {
    $face = Join-Path $portraits "$species.png"
    if (-not (Test-Path -LiteralPath $face -PathType Leaf)) { throw "Missing Colosseum battle portrait: $face" }
    $record = @($faceManifest.portraits | Where-Object { $_.species -eq $species })
    if ($record.Count -ne 1 -or $record[0].member -ne $faceMembers[$species] -or
        $record[0].regular_frame -ne 1 -or
        $record[0].frame_orientation -ne 'vertical_flip_within_each_frame' -or
        (Get-FileHash -Algorithm SHA256 -LiteralPath $face).Hash.ToLowerInvariant() -ne
            [string]$record[0].regular_png_sha256) {
        throw "Colosseum battle portrait provenance differs: $face"
    }
}
$cast = Get-Content -LiteralPath $castScene -Raw | ConvertFrom-Json
$encounter = Get-Content -LiteralPath $encounterScene -Raw | ConvertFrom-Json
if ($encounter.schema -ne 'pokemon-cyberpunk-outskirt-encounter-v4' -or
    $encounter.willie_model -ne 'willie/output/willie_engine.glb' -or
    $encounter.willie_idle_animation -ne 'rider_m_a1_1_Idle' -or
    @($encounter.collision.mesh_nodes).Count -lt 1 -or
    @($encounter.camera.pivot_offset).Count -ne 3 -or
    $encounter.locomotion.walk_speed -le 0 -or
    $encounter.locomotion.run_speed -le $encounter.locomotion.walk_speed) {
    throw 'Unexpected Outskirt overworld encounter scene'
}
if ($cast.schema -ne 'pokemon-cyberpunk-outskirt-battle-preview-v1' -or
    @($cast.actors).Count -ne 6) { throw 'Unexpected battle cast scene' }
$expectedSources = @('scarlet-violet', 'scarlet-violet',
    'colosseum-temporary-no-sv-model', 'scarlet-violet',
    'colosseum-temporary', 'colosseum-temporary')
for ($index = 0; $index -lt $expectedSources.Count; $index++) {
    if ($cast.actors[$index].source_game -ne $expectedSources[$index]) {
        throw "Unexpected battle model provenance for $($cast.actors[$index].display_name)"
    }
}
if (@($cast.actors | Where-Object {
        $_.model -and -not (Test-Path -LiteralPath (Join-Path $castRoot ([string]$_.model)) -PathType Leaf)
    }).Count -gt 0) {
    & py -3.13 (Join-Path $PSScriptRoot 'Prepare-Battle-Models.py') `
        --game-root $projectRoot --gc-cast-root $gcCastRoot --output-root $castRoot
    if ($LASTEXITCODE -ne 0) { throw 'Could not prepare the battle models' }
}
foreach ($actor in $cast.actors) {
    if ($actor.model) {
        $modelPath = Join-Path $castRoot ([string]$actor.model)
        if (-not (Test-Path -LiteralPath $modelPath -PathType Leaf)) {
            throw "Missing battle cast model: $modelPath"
        }
        $actualHash = (Get-FileHash -Algorithm SHA256 -LiteralPath $modelPath).Hash.ToLowerInvariant()
        if ($actualHash -ne [string]$actor.sha256) {
            throw "Battle cast model differs from the published scene: $modelPath"
        }
    }
    if ($actor.native_object) {
        $nativePath = Join-Path $projectRoot ([string]$actor.native_object)
        if (-not (Test-Path -LiteralPath $nativePath -PathType Leaf)) {
            throw "Missing native battle Pokemon: $nativePath"
        }
        if ((Get-FileHash -Algorithm SHA256 -LiteralPath $nativePath).Hash.ToLowerInvariant() -ne
            [string]$actor.native_sha256) {
            throw "Native battle Pokemon differs from the published scene: $nativePath"
        }
    }
}
if (-not $SkipBuild) {
    if (-not (Test-Path -LiteralPath (Join-Path $engineBuild 'CMakeCache.txt') -PathType Leaf)) {
        throw "Configure the engine's build-presentation directory first: $engineBuild"
    }
    & cmake --build $engineBuild --config $Configuration --target PhlosionEditor
    if ($LASTEXITCODE -ne 0) { throw 'Engine editor build failed' }
    if (-not (Test-Path -LiteralPath (Join-Path $gameBuild 'CMakeCache.txt') -PathType Leaf)) {
        if (-not $env:VCPKG_ROOT) { throw 'Set VCPKG_ROOT to configure the game adapter' }
        & cmake -S $projectRoot -B $gameBuild -G 'Visual Studio 18 2026' -A x64 `
            "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" `
            "-DVCPKG_MANIFEST_DIR=$engineRoot" `
            "-DVCPKG_INSTALLED_DIR=$(Join-Path $engineRoot 'build/vcpkg_installed')"
        if ($LASTEXITCODE -ne 0) { throw 'Game adapter configure failed' }
    }
    & cmake --build $gameBuild --config $Configuration --target CyberpunkPreviewRuntime CyberpunkEditorPlugin CyberpunkBattleVfx CyberpunkBattleRules PokemonModelRuntime PokemonModelPreviewPlugin
    if ($LASTEXITCODE -ne 0) { throw 'Game adapter build failed' }
}
foreach ($path in @($editor, $editorPlugin, $gamePlugin, $rulesPlugin, $modelPreviewPlugin, $modelRuntimePlugin)) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing executable: $path" }
}
if (-not (Test-Path -LiteralPath $worldMaterialProfile -PathType Leaf) -or
    -not (Test-Path -LiteralPath $worldMaterialShaders -PathType Container)) {
    throw 'Missing shared model material profile. Build the game model provider targets first.'
}
$pluginDirectory = Join-Path $projectRoot ".phlosion/editor/$Configuration"
New-Item -ItemType Directory -Path $pluginDirectory -Force | Out-Null
Copy-StagedFile $editorPlugin (Join-Path $pluginDirectory 'CyberpunkEditorPlugin.dll')
Copy-StagedFile $modelPreviewPlugin (Join-Path $pluginDirectory 'PokemonModelPreviewPlugin.dll')
Copy-StagedFile $modelRuntimePlugin (Join-Path $pluginDirectory 'PokemonModelRuntime.dll')
$previewRuntimeLibraries = if ($Configuration -eq 'Debug') { @(
    'SDL2d.dll', 'SDL2_ttfd.dll', 'fastgltf.dll', 'ktx.dll',
    'freetyped.dll', 'libpng16d.dll', 'zlibd1.dll',
    'brotlicommon.dll', 'brotlidec.dll', 'bz2d.dll',
    'simdjson.dll', 'zstd.dll'
) } else { @(
    'SDL2.dll', 'SDL2_ttf.dll', 'fastgltf.dll', 'ktx.dll',
    'freetype.dll', 'libpng16.dll', 'zlib1.dll',
    'brotlicommon.dll', 'brotlidec.dll', 'bz2.dll',
    'simdjson.dll', 'zstd.dll'
) }
foreach ($name in $previewRuntimeLibraries) {
    $source = Join-Path $gameBuild "$Configuration/$name"
    if (-not (Test-Path -LiteralPath $source -PathType Leaf)) {
        $installed = (Select-String -LiteralPath (Join-Path $gameBuild 'CMakeCache.txt') -Pattern '^VCPKG_INSTALLED_DIR:PATH=(.+)$').Matches[0].Groups[1].Value
        $dependencyBin = if ($Configuration -eq 'Debug') { 'x64-windows/debug/bin' } else { 'x64-windows/bin' }
        $source = Join-Path (Join-Path $installed $dependencyBin) $name
    }
    if (-not (Test-Path -LiteralPath $source -PathType Leaf)) {
        throw "Missing model runtime library: $source"
    }
    Copy-StagedFile $source (Join-Path $pluginDirectory $name)
    Copy-StagedFile $source (Join-Path $gameBuild "$Configuration/$name")
    $engineDependency = Join-Path $engineBin $name
    if (-not (Test-Path -LiteralPath $engineDependency -PathType Leaf)) {
        Copy-StagedFile $source $engineDependency
    }
}

$names = @('PHLOSION_OUTSKIRT_BATTLE_GLB', 'PHLOSION_OUTSKIRT_ENVIRONMENT_GLB',
    'PHLOSION_OUTSKIRT_STORY_JSON', 'PHLOSION_OUTSKIRT_STORY_ROOT',
    'PHLOSION_OUTSKIRT_INTERIOR_JSON', 'PHLOSION_OUTSKIRT_INTERIOR_ROOT',
    'PHLOSION_OUTSKIRT_ENCOUNTER_JSON', 'PHLOSION_OUTSKIRT_WES_GLB',
    'PHLOSION_BATTLE_CAST_ROOT', 'PHLOSION_BATTLE_SCENE_JSON', 'PHLOSION_COLOSSEUM_MODEL_ROOT',
    'PHLOSION_BATTLE_POKEMON_ROOT', 'PHLOSION_BATTLE_POKEMON_PLUGIN', 'PHLOSION_MODEL_PROBE_ROOT',
    'PHLOSION_BATTLE_HUD_PNG', 'PHLOSION_BATTLE_PORTRAIT_DIR', 'PHLOSION_BATTLE_PORTRAIT_FRAME_PNG', 'PHLOSION_BATTLE_STATUS_DETAILS_PNG', 'PHLOSION_BATTLE_FONT_PNG', 'PHLOSION_BATTLE_COMMAND_FRAME_PNG', 'PHLOSION_BATTLE_COMMAND_FONT_PNG', 'PHLOSION_BATTLE_MOVE_FONT_PNG', 'PHLOSION_BATTLE_MESSAGE_FONT_PNG', 'PHLOSION_BATTLE_MOVE_TYPE_PNG', 'PHLOSION_BATTLE_VFX_PLUGIN',
    'PHLOSION_BATTLE_RULES_PLUGIN', 'PHLOSION_BATTLE_RULES_JSON',
    'PHLOSION_VFX_LIBRARY_ROOT', 'PHLOSION_FIELD_PROFILE_JSON', 'PHLOSION_FIELD_UI_ROOT',
    'PHLOSION_EXPLORATION_CASE', 'PHLOSION_EXPLORATION_API',
    'PHLOSION_EXPLORATION_AUTOMATION', 'PHLOSION_EXPLORATION_HANDSHAKE',
    'PHLOSION_BACKEND_SCREENSHOT_PATH', 'PHLOSION_BACKEND_SCREENSHOT_FRAME',
    'PHLOSION_BATTLE_AUDIO_OUTPUT')
$previous = @{}
foreach ($name in $names) { $previous[$name] = [Environment]::GetEnvironmentVariable($name, 'Process') }
Push-Location $engineRoot
try {
    [Environment]::SetEnvironmentVariable('PHLOSION_OUTSKIRT_BATTLE_GLB', $field.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_OUTSKIRT_STORY_JSON', $(if ($SkipOpening) { $null } else { $storyScene }), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_OUTSKIRT_STORY_ROOT', $(if ($SkipOpening) { $null } else { $storyRoot }), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_OUTSKIRT_INTERIOR_JSON', $(if ($SkipOpening) { $null } else { $interiorScene }), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_OUTSKIRT_INTERIOR_ROOT', $(if ($SkipOpening) { $null } else { $interiorRoot }), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_OUTSKIRT_ENVIRONMENT_GLB', $outdoor.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_OUTSKIRT_ENCOUNTER_JSON', $encounterScene.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_OUTSKIRT_WES_GLB', $wes.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_CAST_ROOT', $castRoot.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_COLOSSEUM_MODEL_ROOT', $gcCastRoot.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_SCENE_JSON', $castScene.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_POKEMON_ROOT', $projectRoot.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_POKEMON_PLUGIN', (Join-Path $pluginDirectory 'PokemonModelRuntime.dll').Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_MODEL_PROBE_ROOT', $modelProbeRoot.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_HUD_PNG', $hud.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_PORTRAIT_FRAME_PNG', $portraitFrame.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_STATUS_DETAILS_PNG', $statusDetails.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_FONT_PNG', $font.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_COMMAND_FRAME_PNG', $commandFrame.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_COMMAND_FONT_PNG', $commandFont.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_MOVE_FONT_PNG', $moveFont.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_MESSAGE_FONT_PNG', $messageFont.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_MOVE_TYPE_PNG', $moveType.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_VFX_PLUGIN', $gamePlugin.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_VFX_LIBRARY_ROOT', $vfxLibraryRoot.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_RULES_PLUGIN', $rulesPlugin.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_RULES_JSON', $rulesConfig.Replace('\', '/'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_FIELD_PROFILE_JSON', (Join-Path $projectRoot 'config/scenes/outskirt_field_menu.json'), 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_FIELD_UI_ROOT', $FieldUiRoot, 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_EXPLORATION_CASE', 'outskirt-encounter', 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_EXPLORATION_API', $Renderer, 'Process')
    [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_PORTRAIT_DIR', $portraits.Replace('\', '/'), 'Process')
    $arguments = @("--project=$project", "--renderer=$Renderer", '--game-preview=exploration',
        '--play-game-preview', "--game-aspect=$GameAspect")
    if ($Probe) {
        $aspectName = $GameAspect.Replace(':', 'x')
        $output = Join-Path $projectRoot "artifacts/editor-setup/$Renderer-$aspectName"
        New-Item -ItemType Directory -Path $output -Force | Out-Null
        $handshake = Join-Path $output 'handshake.json'
        $screenshot = Join-Path $output 'game.png'
        $log = Join-Path $output 'editor.log'
        [Environment]::SetEnvironmentVariable('PHLOSION_EXPLORATION_AUTOMATION', '1', 'Process')
        [Environment]::SetEnvironmentVariable('PHLOSION_EXPLORATION_HANDSHAKE', $handshake.Replace('\', '/'), 'Process')
        [Environment]::SetEnvironmentVariable('PHLOSION_BACKEND_SCREENSHOT_PATH', $screenshot.Replace('\', '/'), 'Process')
        [Environment]::SetEnvironmentVariable('PHLOSION_BACKEND_SCREENSHOT_FRAME', '5', 'Process')
        [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_AUDIO_OUTPUT', '0', 'Process')
        $arguments += @('--hidden', '--fixed-delta=0.016666667', '--frames=6',
            "--state-directory=$(Join-Path $output 'state')")
        $started = [DateTime]::UtcNow
        $ErrorActionPreference = 'Continue'
        try {
            & $editor @arguments *> $log
            $nativeExitCode = $LASTEXITCODE
        } finally { $ErrorActionPreference = 'Stop' }
        if ($nativeExitCode -ne 0) { throw "Editor probe exited $nativeExitCode; see $log" }
        foreach ($path in @($handshake, $screenshot)) {
            if (-not (Test-Path -LiteralPath $path -PathType Leaf) -or
                (Get-Item -LiteralPath $path).LastWriteTimeUtc -lt $started) {
                throw "Missing or stale editor probe output: $path"
            }
        }
        $state = Get-Content -LiteralPath $handshake -Raw | ConvertFrom-Json
        if ($state.schema -ne 'phlosion-outskirt-encounter-v1' -or
            $state.mode -ne 'overworld' -or @($state.imports).Count -ne $(if ($SkipOpening) { 3 } else { 12 }) -or
            $state.exploration.case -ne 'outskirt-encounter' -or
            $state.exploration.can_interact -or $state.exploration.world_map.phase -ne 'field') {
            throw "Outskirt overworld did not load Wes and Willie away from interaction range: $handshake"
        }
        Write-Host "PASS $Renderer editor probe: $screenshot"
    } else {
        foreach ($name in @('PHLOSION_EXPLORATION_AUTOMATION', 'PHLOSION_EXPLORATION_HANDSHAKE',
                'PHLOSION_BACKEND_SCREENSHOT_PATH', 'PHLOSION_BACKEND_SCREENSHOT_FRAME')) {
            [Environment]::SetEnvironmentVariable($name, $null, 'Process')
        }
        [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_AUDIO_OUTPUT', '1', 'Process')
        if ($Detached) {
            Start-Process -FilePath $editor -WorkingDirectory $engineRoot `
                -ArgumentList ($arguments | ForEach-Object { '"' + $_ + '"' })
            return
        }
        $ErrorActionPreference = 'Continue'
        try {
            & $editor @arguments
            $nativeExitCode = $LASTEXITCODE
        } finally { $ErrorActionPreference = 'Stop' }
        if ($nativeExitCode -ne 0) { throw "Editor exited $nativeExitCode" }
    }
} finally {
    Pop-Location
    foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name, $previous[$name], 'Process') }
}
