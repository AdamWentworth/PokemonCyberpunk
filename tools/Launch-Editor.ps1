[CmdletBinding()]
param(
    [ValidateSet('auto','vulkan', 'd3d12')]
    [string]$Renderer = 'auto',
    [ValidateSet('low','medium','high','ultra')]
    [string]$GraphicsQuality = '',
    [ValidateSet('Debug', 'RelWithDebInfo', 'Release')]
    [string]$Configuration = 'RelWithDebInfo',
    [ValidateSet('16:9', '21:9')]
    [string]$GameAspect = '16:9',
    [string]$DepotRoot,
    [string]$BattleCastRoot,
    [string]$FieldUiRoot,
    [string]$ModelCatalogRoot,
    [string]$VfxLibraryRoot,
    [ValidateSet("legacy", "noon", "dawn", "sunset", "night", "cycle")]
    [string]$EnvironmentPreset = "cycle",
    [double]$WorldHour = -1,
    [ValidateRange(1,86400)][double]$DayLengthSeconds = 120,
    [ValidateSet('clear','cloudy','overcast','sandstorm','cycle')][string]$WeatherPreset = 'cycle',
    [ValidateRange(1,86400)][double]$WeatherCycleSeconds = 180,
    [uint32]$WeatherSeed = 417,
    [ValidateSet('cycle','light','steady','heavy')][string]$RainPreset = 'cycle',
    [ValidateSet('current','cp2077','cp2077-v2','cp2077-v3','cp2077-v4','hybrid-experiment')][string]$RainStyle = 'hybrid-experiment',
    [ValidateSet('current','cp2077')][string]$RainAudio = 'cp2077',
    [switch]$MuteWeatherAudio,
    [switch]$Probe,
    [switch]$ProbeSceneSwitch,
    [switch]$ProbeRainComparisons,
    [string]$RainComparison,
    [string]$ProbeOutputRoot,
    [switch]$SkipBuild,
    [switch]$SkipOpening,
    [switch]$SkyReview,
    [switch]$NightLightsPreview,
    [switch]$OutskirtBlockout,
    [switch]$OutskirtStation,
    [switch]$ColosseumOutskirt,
    [string]$StationSource,
    [string]$BlockoutSource,
    [switch]$Detached,
    [string]$DetachedLogDirectory,
    [string]$ExportPreparedEnvironment,
    [switch]$Walkthrough,
    [switch]$OpenSceneView,
    [switch]$LegacyEditor,
    [string]$QtEditorExecutable,
    [string[]]$QtEditorArguments = @()
)

$ErrorActionPreference = 'Stop'
$projectRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$customQtEditor = $PSBoundParameters.ContainsKey('QtEditorExecutable')
if ($ExportPreparedEnvironment -and ($Probe -or $Detached -or $LegacyEditor)) {
    throw '-ExportPreparedEnvironment prepares the Qt project without launching it.'
}
if ($Walkthrough -and ($OpenSceneView -or $LegacyEditor -or $Probe -or $RainComparison -or
    $ColosseumOutskirt -or $OutskirtBlockout -or $ExportPreparedEnvironment)) {
    throw '-Walkthrough starts the main Outskirt Stand in Qt Game view.'
}
if ($OpenSceneView -and $Probe) { throw 'Use -OpenSceneView for normal editor launches.' }
$preparedEnvironmentPath = if ($ExportPreparedEnvironment) {
    $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($ExportPreparedEnvironment)
}
if ($DetachedLogDirectory -and (!$Detached -or $Probe)) {
    throw '-DetachedLogDirectory requires a detached editor launch.'
}
if ($DetachedLogDirectory) {
    $DetachedLogDirectory = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($DetachedLogDirectory)
}
if ($LegacyEditor -and ($customQtEditor -or $QtEditorArguments.Count -or $OpenSceneView)) {
    throw '-LegacyEditor cannot be combined with Qt editor options'
}
if ($customQtEditor) {
    if (!$QtEditorExecutable -or !(Test-Path -LiteralPath $QtEditorExecutable -PathType Leaf)) {
        throw "Missing Qt editor executable: $QtEditorExecutable"
    }
    $QtEditorExecutable = (Resolve-Path -LiteralPath $QtEditorExecutable).Path
}
if ($ProbeSceneSwitch -and (!$Probe -or $OutskirtBlockout)) { throw '-ProbeSceneSwitch requires -Probe and a station/reference location' }
if ($ProbeRainComparisons -and (!$Probe -or $OutskirtBlockout -or $ProbeSceneSwitch)) { throw '-ProbeRainComparisons requires -Probe and cannot combine with blockout or -ProbeSceneSwitch' }
if ($RainComparison -and ($OutskirtBlockout -or $ColosseumOutskirt)) { throw '-RainComparison uses the recreated station' }
if (-not $PSBoundParameters.ContainsKey('RainPreset') -and $WeatherPreset -ne 'cycle') { $RainPreset = 'steady' }
function Copy-StagedFile([string]$Source, [string]$Destination) {
    if ((Test-Path -LiteralPath $Destination -PathType Leaf) -and
        (Get-FileHash -LiteralPath $Source).Hash -eq
        (Get-FileHash -LiteralPath $Destination).Hash) { return }
    try {
        Copy-Item -LiteralPath $Source -Destination $Destination -Force
    } catch {
        throw "Could not update staged editor input $Destination. Close the editor or standalone game using it and retry. $($_.Exception.Message)"
    }
}
function Write-PreparedJson([string]$Destination, $Value) {
    $parent = Split-Path -LiteralPath $Destination
    [void][IO.Directory]::CreateDirectory($parent)
    $temporary = Join-Path $parent ([IO.Path]::GetRandomFileName())
    try {
        [IO.File]::WriteAllText($temporary, ($Value | ConvertTo-Json -Depth 8) + "`n", [Text.UTF8Encoding]::new($false))
        if ([IO.File]::Exists($Destination)) {
            [IO.File]::Replace($temporary, $Destination, [NullString]::Value)
        } else {
            [IO.File]::Move($temporary, $Destination)
        }
    } finally {
        if ([IO.File]::Exists($temporary)) { [IO.File]::Delete($temporary) }
    }
}
& (Join-Path $PSScriptRoot 'Get-ProjectRenderers.ps1') -Requested @($Renderer)
if ($Renderer -eq 'auto' -and $Probe) { $Renderer = @(& (Join-Path $PSScriptRoot 'Get-ProjectRenderers.ps1'))[0] }
. (Join-Path $PSScriptRoot 'CyberpunkContent.ps1')
& py -3.13 (Join-Path $PSScriptRoot 'asset_packages.py') ensure --id scene-shaders-v1
if ($LASTEXITCODE -ne 0) { throw 'Prepared scene shaders are missing or changed.' }
& py -3.13 (Join-Path $PSScriptRoot 'asset_packages.py') ensure --id colosseum-cries-v1 --id wes-v004
if ($LASTEXITCODE -ne 0) { throw 'Prepared Pokemon cries or the station Wes package are missing or changed.' }
& py -3.13 (Join-Path $PSScriptRoot 'asset_packages.py') ensure --id cp2077-sandstorm-v1
if ($LASTEXITCODE -ne 0) { throw 'Prepared sandstorm content is missing or changed.' }
if ($DepotRoot -and -not (Test-Path -LiteralPath (Join-Path $DepotRoot 'publication-colosseum-runtime-v1.json') -PathType Leaf)) {
    & (Join-Path $PSScriptRoot 'Verify-Colosseum-Sources.ps1') -DepotRoot $DepotRoot
} else {
    $contentOptions = @()
    if ($DepotRoot) { $contentOptions = @('--target', $DepotRoot) }
    & py -3.13 (Join-Path $PSScriptRoot 'asset_packages.py') ensure --id colosseum-runtime-v1 @contentOptions
    if ($LASTEXITCODE -ne 0) { throw 'Prepared Colosseum runtime content is missing or changed.' }
}
$rootOptions = @{}
$referenceSkipOpening = $SkipOpening.IsPresent
foreach ($key in @('DepotRoot','BattleCastRoot','FieldUiRoot','ModelCatalogRoot','VfxLibraryRoot')) {
    if ($PSBoundParameters.ContainsKey($key)) { $rootOptions[$key] = $PSBoundParameters[$key] }
}
# The Qt project picker reuses the installed plugin. A staged copy of its
# effects keeps a newer working checkout from breaking that build on open.
if ($SkipBuild -and !$VfxLibraryRoot) {
    $plugin = Join-Path $projectRoot "build/$Configuration/CyberpunkBattleVfx.dll"
    if (Test-Path -LiteralPath $plugin -PathType Leaf) {
        $digest = (Get-FileHash -LiteralPath $plugin -Algorithm SHA256).Hash.ToLowerInvariant()
        $staged = Join-Path $projectRoot ".phlosion/vfx/$digest"
        if (Test-Path -LiteralPath "$staged/effects" -PathType Container) { $rootOptions.VfxLibraryRoot = $staged }
    }
}
if (@($OutskirtStation, $OutskirtBlockout, $ColosseumOutskirt | Where-Object { $_ }).Count -gt 1) {
    throw 'Choose one of -OutskirtStation, -OutskirtBlockout or -ColosseumOutskirt'
}
if (!$OutskirtBlockout -and !$ColosseumOutskirt) { $OutskirtStation = $true }
if ($StationSource -and !$OutskirtStation) { throw '-StationSource requires -OutskirtStation' }
if ($OutskirtStation) {
    if ($BlockoutSource) { throw 'Use -StationSource for the detailed station' }
    $prepareOptions = @{}
    if ($StationSource) { $prepareOptions.SourceBlend = $StationSource }
    & (Join-Path $PSScriptRoot 'Prepare-Outskirt-Station.ps1') @prepareOptions
    $rootOptions.BlockoutRoot = Join-Path $projectRoot '.phlosion/outskirt-station/v1'
    $SkipOpening = $true
} elseif ($OutskirtBlockout) {
    $prepareOptions = @{}
    if ($BlockoutSource) { $prepareOptions.SourceBlend = $BlockoutSource }
    & (Join-Path $PSScriptRoot 'Prepare-Outskirt-Blockout.ps1') @prepareOptions
    $rootOptions.BlockoutRoot = Join-Path $projectRoot '.phlosion/outskirt-blockout/v1'
    $SkipOpening = $true
} elseif ($BlockoutSource) { throw '-BlockoutSource requires -OutskirtBlockout' }
$paths = Get-CyberpunkContentPaths -ProjectRoot $projectRoot -Configuration $Configuration @rootOptions
$referenceOptions = $rootOptions.Clone()
$referenceOptions.Remove('BlockoutRoot')
$referencePaths = Get-CyberpunkContentPaths -ProjectRoot $projectRoot -Configuration $Configuration @referenceOptions
$engineRoot = (Resolve-Path -LiteralPath $paths.EngineRoot).Path
$vfxLibraryRoot = (Resolve-Path -LiteralPath $paths.VfxLibraryRoot).Path
$FieldUiRoot = $paths.FieldUiRoot
$ModelCatalogRoot = $paths.ModelCatalogRoot
$defaultQtEditorPath = Join-Path $engineRoot "build/$Configuration/qt-editor/PhlosionQtEditor.exe"
$publishedBuild = if (!$customQtEditor -or $QtEditorExecutable -eq [IO.Path]::GetFullPath($defaultQtEditorPath)) {
    $requestedHost = if ($LegacyEditor) { 'legacy' }
        elseif ($customQtEditor -or $QtEditorArguments.Count -or $OpenSceneView -or $Walkthrough -or $ExportPreparedEnvironment) { 'qt' }
        else { 'any' }
    & (Join-Path $PSScriptRoot 'Test-PublishedEditorBuild.ps1') -ProjectRoot $projectRoot -EngineRoot $engineRoot `
        -Configuration $Configuration -Resolve -RequestedHost $requestedHost
}
$useQt = !$LegacyEditor -and $publishedBuild.EditorHost -ne 'legacy'
$engineBuild = if ($publishedBuild) { $publishedBuild.EngineBuild }
    else { Join-Path $engineRoot $(if ($useQt) { 'build' } else { 'build-presentation' }) }
$gameBuild = Join-Path $projectRoot 'build'
$project = Join-Path $projectRoot 'phlosion.project.json'
$editor = if ($publishedBuild) { $publishedBuild.EditorPath }
    elseif ($customQtEditor) { $QtEditorExecutable }
    elseif ($useQt) { $defaultQtEditorPath }
    else { Join-Path $engineBuild "$Configuration/PhlosionEditor.exe" }
$engineBin = Split-Path -Parent $editor
if ($useQt -and $SkipBuild -and !(Test-Path -LiteralPath $editor -PathType Leaf)) {
    throw "Missing Qt editor executable: $editor. Build PhlosionQtEditor in $Configuration or use -LegacyEditor."
}
& (Join-Path $PSScriptRoot 'Attach-Pokemon-Catalog.ps1') -CatalogRoot $ModelCatalogRoot
$editorPlugin = Join-Path $gameBuild "$Configuration/CyberpunkEditorPlugin.dll"
$modelPreviewPlugin = Join-Path $gameBuild "$Configuration/PokemonModelPreviewPlugin.dll"
$modelRuntimePlugin = Join-Path $gameBuild "$Configuration/PokemonModelRuntime.dll"
$worldMaterialProfile = Join-Path $projectRoot 'config/render/world_materials.json'
$worldMaterialShaders = Join-Path $projectRoot '.phlosion/materials/world'
$gamePlugin = $paths.gamePlugin
$rulesPlugin = $paths.rulesPlugin
$rulesConfig = $paths.rulesConfig
$field = $paths.field
$outdoor = $paths.outdoor
$wes = $paths.wes
$hud = $paths.hud
$portraitFrame = $paths.portraitFrame
$statusDetails = $paths.statusDetails
$commandFrame = $paths.commandFrame
$moveType = $paths.moveType
$commandFont = $paths.commandFont
$commandFontManifest = $paths.commandFontManifest
$moveFont = $paths.moveFont
$moveFontManifest = $paths.moveFontManifest
$messageFont = $paths.messageFont
$messageFontManifest = $paths.messageFontManifest
$portraits = $paths.portraits
$portraitManifest = $paths.portraitManifest
$font = $paths.font
$fontManifest = $paths.fontManifest
$castRoot = $paths.castRoot
$gcCastRoot = $paths.gcCastRoot
$castScene = $paths.castScene
$encounterScene = $paths.encounterScene
$storyRoot = $paths.storyRoot
$interiorRoot = $paths.interiorRoot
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
if ($RainAudio -eq 'cp2077') {
    $audioArguments = @('--verify-only')
    if ($env:PHLOSION_CP2077_RAIN_AUDIO_ROOT) { $audioArguments += @('--output',$env:PHLOSION_CP2077_RAIN_AUDIO_ROOT) }
    & py -3.13 (Join-Path $PSScriptRoot 'prepare_cp2077_rain_audio.py') @audioArguments
    if ($LASTEXITCODE -ne 0) { throw 'CP2077 rain audio is missing or changed. Run tools/prepare_cp2077_rain_audio.py.' }
} else {
    & py -3.13 (Join-Path $PSScriptRoot 'Prepare-Rain-Audio.py') --library $vfxLibraryRoot
    if ($LASTEXITCODE -ne 0) { throw 'Rain Dance weather audio preparation failed. Restore the verified source export and retry.' }
}
if ($RainStyle -eq 'current') { foreach ($index in 1..8) {
    $rainTexture = Join-Path $vfxLibraryRoot "effects/colosseum/rain-dance/textures/attack-$index.png"
    if (-not (Test-Path -LiteralPath $rainTexture -PathType Leaf)) {
        throw "Missing Rain Dance weather texture: $rainTexture. Restore the VFXLibrary content."
    }
} }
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
    [string]$commandFontRecord.source_rel_sha256 -ne '0c89e679305f5e84eff3c774b542120c727ff350a0841cfc516235b3556df69e' -or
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
    @($fontRecord.sources).Count -lt 4 -or
    [string]$fontRecord.gender_glyphs.male -ne '{' -or
    [string]$fontRecord.gender_glyphs.female -ne '}' -or
    @('POOCHYENA17/8'.ToCharArray() | Where-Object {
        -not ([string]$fontRecord.reference_glyphs).Contains([string]$_)
    }).Count -gt 0) {
    throw "GameCube battle font provenance differs: $fontManifest"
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
$stationWes = $cast.actors[4].station_character
$stationPublication = Get-Content -LiteralPath (Join-Path $paths.StationWesRoot 'publication-wes-v004.json') -Raw | ConvertFrom-Json
$stationModel = @($stationPublication.files | Where-Object { $_.path -eq $stationWes.model })
if ($stationModel.Count -ne 1 -or $stationModel[0].sha256 -ne $stationWes.sha256) {
    throw 'The station trainer and the published field model differ.'
}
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
if (-not $SkipBuild -and -not $publishedBuild) {
    if (!$customQtEditor) {
        $cache = Join-Path $engineBuild 'CMakeCache.txt'
        $target = if ($useQt) { 'PhlosionQtEditor' } else { 'PhlosionEditor' }
        if ($useQt -and (!(Test-Path -LiteralPath $cache -PathType Leaf) -or
            !(Select-String -LiteralPath $cache -Pattern '^PHLOSION_BUILD_QT_EDITOR_PROTOTYPE:BOOL=(ON|TRUE|YES|1)$' -Quiet))) {
            throw "Configure the Qt editor in $engineRoot with cmake --preset vs2026-qt -DQt6_ROOT=<MSVC x64 Qt kit>."
        }
        if (!(Test-Path -LiteralPath $cache -PathType Leaf)) {
            throw "Configure the engine's build-presentation directory first: $engineBuild"
        }
        & cmake --build $engineBuild --config $Configuration --target $target
        if ($LASTEXITCODE -ne 0) { throw "Engine editor build failed: $target" }
    }
    if (-not (Test-Path -LiteralPath (Join-Path $gameBuild 'CMakeCache.txt') -PathType Leaf)) {
        if (-not $env:VCPKG_ROOT) { throw 'Set VCPKG_ROOT to configure the game adapter' }
        & cmake -S $projectRoot -B $gameBuild -G 'Visual Studio 18 2026' -A x64 `
            "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" `
            "-DVCPKG_MANIFEST_DIR=$engineRoot" `
            "-DVCPKG_INSTALLED_DIR=$(Join-Path $engineRoot 'build/vcpkg_installed')"
        if ($LASTEXITCODE -ne 0) { throw 'Game adapter configure failed' }
    }
    & cmake --build $gameBuild --config $Configuration --target CyberpunkRuntime CyberpunkEditorPlugin CyberpunkBattleVfx CyberpunkBattleRules PokemonModelRuntime PokemonModelPreviewPlugin
    if ($LASTEXITCODE -ne 0) { throw 'Game adapter build failed' }
}
if ($OutskirtStation -and $StationSource) {
    & (Join-Path $PSScriptRoot 'Prepare-Outskirt-Bounce.ps1') -Configuration $Configuration
}
foreach ($path in @($editor, $editorPlugin, $gamePlugin, $rulesPlugin, $modelPreviewPlugin, $modelRuntimePlugin)) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing executable: $path" }
}
if (-not (Test-Path -LiteralPath $worldMaterialProfile -PathType Leaf) -or
    -not (Test-Path -LiteralPath $worldMaterialShaders -PathType Container)) {
    throw 'Missing shared model material profile. Build the game model provider targets first.'
}
$pluginDirectory = $paths.PluginDirectory
New-Item -ItemType Directory -Path $pluginDirectory -Force | Out-Null
Copy-StagedFile $editorPlugin (Join-Path $pluginDirectory 'CyberpunkEditorPlugin.dll')
Copy-StagedFile $modelPreviewPlugin (Join-Path $pluginDirectory 'PokemonModelPreviewPlugin.dll')
Copy-StagedFile $modelRuntimePlugin (Join-Path $pluginDirectory 'PokemonModelRuntime.dll')
$standaloneRuntime = Join-Path $gameBuild "$Configuration/CyberpunkRuntime.exe"
if (Test-Path -LiteralPath $standaloneRuntime -PathType Leaf) {
    Copy-StagedFile $standaloneRuntime (Join-Path $pluginDirectory 'CyberpunkRuntime.exe')
}
$editorLibraries = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'editor_build_libraries.json') -Raw | ConvertFrom-Json
$previewRuntimeLibraries = if ($Configuration -eq 'Debug') { $editorLibraries.Debug } else { $editorLibraries.Release }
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

$inputs = Get-CyberpunkBattleEnvironment -Paths $paths -BattleRules
if ($publishedBuild) {
    $inputs.PHLOSION_VULKAN_SHADER_DIR = Join-Path $engineBuild 'generated/vulkan'
}
$inputs.PHLOSION_EDITOR_LOCATIONS_JSON = $null
$inputs.PHLOSION_EDITOR_LOCATION_TRACE = $null
if (!$OutskirtBlockout) {
    $stationRoot = Join-Path $projectRoot '.phlosion/outskirt-station/v1'
    $locations = @{
        schema = 'cyberpunk-editor-locations-v1'
        locations = @{
            'fixture/scene' = @{
                environment = Join-Path $stationRoot 'station.glb'
                battle = Join-Path $stationRoot 'station.glb'
                encounter = Join-Path $stationRoot 'encounter.json'
                profile = Join-Path $stationRoot 'profile.json'
            }
            'outskirt/colosseum' = @{
                environment = $referencePaths.Outdoor
                battle = $referencePaths.Field
                encounter = $referencePaths.EncounterScene
                story = $(if ($referenceSkipOpening) { '' } else { $referencePaths.StoryScene })
                story_root = $referencePaths.StoryRoot
                interior = $(if ($referenceSkipOpening) { '' } else { $referencePaths.InteriorScene })
                interior_root = $referencePaths.InteriorRoot
            }
        }
    }
    $catalogPath = if ($preparedEnvironmentPath) {
        [IO.Path]::ChangeExtension($preparedEnvironmentPath, '.locations.json')
    } else {
        Join-Path $projectRoot '.phlosion/editor/outskirt-locations.json'
    }
    $rainComparisons = Get-Content -LiteralPath (Join-Path $projectRoot 'config/scenes/rain_comparisons.json') -Raw | ConvertFrom-Json
    if ($rainComparisons.schema -ne 'cyberpunk-rain-comparisons-v1') { throw 'Unexpected rain comparison catalog' }
    if ($RainComparison -or $ProbeRainComparisons) {
        # Keep experimental setups out of the normal project. A review descriptor
        # beside the main one retains the same portable content/plugin roots.
        $reviewProject = Get-Content -LiteralPath $project -Raw | ConvertFrom-Json
        foreach ($comparison in $rainComparisons.scenes) {
            $location = $locations.locations['fixture/scene'].Clone()
            $location.rain_comparison = $comparison
            $location.display_name = $comparison.name
            $locations.locations[$comparison.id] = $location
            $reviewProject.scenes += [pscustomobject]@{
                scene_id=$comparison.id; display_name=$comparison.name; category='Rain comparisons'
                environment_asset_id='fixture/environment'; status='implemented'
                authored_scene_path='config/scenes/outskirt_station_layout.json'
            }
        }
        $project = Join-Path $projectRoot 'phlosion.rain-review.project.json'
        [IO.File]::WriteAllText($project, ($reviewProject | ConvertTo-Json -Depth 8), [Text.UTF8Encoding]::new($false))
    }
    if ($RainComparison -and $RainComparison -notin @($rainComparisons.scenes.id)) { throw "Unknown rain comparison: $RainComparison" }
    Write-PreparedJson $catalogPath $locations
    $inputs.PHLOSION_EDITOR_LOCATIONS_JSON = $catalogPath
}
$inputs.PHLOSION_OUTSKIRT_CHARACTER_PREFAB_ROOT = Join-Path $projectRoot "config/characters"
$inputs.PHLOSION_OUTSKIRT_STORY_JSON = if ($SkipOpening) { $null } else { $paths.StoryScene }
$inputs.PHLOSION_OUTSKIRT_STORY_ROOT = if ($SkipOpening) { $null } else { $paths.StoryRoot }
$inputs.PHLOSION_OUTSKIRT_INTERIOR_JSON = if ($SkipOpening) { $null } else { $paths.InteriorScene }
$inputs.PHLOSION_OUTSKIRT_INTERIOR_ROOT = if ($SkipOpening) { $null } else { $paths.InteriorRoot }
$inputs.PHLOSION_COLOSSEUM_MODEL_ROOT = $paths.GcCastRoot
$inputs.PHLOSION_MODEL_PROBE_ROOT = $paths.ModelProbeRoot
$inputs.PHLOSION_FIELD_PROFILE_JSON = "$($paths.ProjectRoot)/config/scenes/outskirt_field_menu.json"
$inputs.PHLOSION_FIELD_UI_ROOT = $paths.FieldUiRoot
$inputs.PHLOSION_EXPLORATION_CASE = 'outskirt-encounter'
$inputs.PHLOSION_OUTSKIRT_LOCATION = if ($OutskirtStation) { 'station' } elseif ($OutskirtBlockout) { 'blockout' } else { 'colosseum' }
$inputs.PHLOSION_EXPLORATION_API = if ($Renderer -eq 'auto') { $null } else { $Renderer }
if ($GraphicsQuality) { $inputs.CYBERPUNK_GRAPHICS_QUALITY = $GraphicsQuality }
$inputs.PHLOSION_WORLD_ENVIRONMENT = $EnvironmentPreset
$inputs.PHLOSION_ENABLE_NIGHT_LIGHTS = if ($NightLightsPreview) { '1' } else { '0' }
if ($SkyReview) {
    $inputs.PHLOSION_EXPLORATION_CAMERA_PITCH = "0.08"
    $inputs.PHLOSION_EXPLORATION_CAMERA_YAW = "0"
}
$inputs.PHLOSION_WORLD_HOUR = $WorldHour.ToString([Globalization.CultureInfo]::InvariantCulture)
$inputs.PHLOSION_WORLD_CYCLE_SECONDS = $DayLengthSeconds.ToString([Globalization.CultureInfo]::InvariantCulture)
$inputs.PHLOSION_WORLD_WEATHER = $WeatherPreset
$inputs.PHLOSION_RAIN_PRESET = $RainPreset
$inputs.PHLOSION_RAIN_STYLE = $RainStyle
$inputs.PHLOSION_RAIN_INTENSITY = $null
$inputs.PHLOSION_RAIN_SWEEP = $null
$inputs.PHLOSION_WEATHER_AUDIO_STYLE = $RainAudio
$inputs.PHLOSION_DISABLE_CLOUD_LAYERS = '0'
$inputs.PHLOSION_DISABLE_RAIN = '0'
$inputs.PHLOSION_DISABLE_SURFACE_WEATHER = '0'
$inputs.PHLOSION_DISABLE_PUDDLES = '0'
$inputs.PHLOSION_WORLD_WETNESS_REVIEW_SECONDS = '0'
$inputs.PHLOSION_WEATHER_AUDIO_CAPTURE = $null
$inputs.PHLOSION_WEATHER_AUDIO_OUTPUT = if ($Probe -or $MuteWeatherAudio) { '0' } else { '1' }
$inputs.PHLOSION_WORLD_WEATHER_CYCLE_SECONDS = $WeatherCycleSeconds.ToString([Globalization.CultureInfo]::InvariantCulture)
$inputs.PHLOSION_WORLD_WEATHER_SEED = $WeatherSeed.ToString([Globalization.CultureInfo]::InvariantCulture)
$inputs.CYBERPUNK_REVIEW_EXPORTER = $null
$inputs.CYBERPUNK_COOKED_ASSET_INSPECTOR = $null
if ($useQt -and $OutskirtStation -and !$Probe) {
    $reviewProgram = & py -3.13 -c 'import sys; print(sys.executable)'
    if ($LASTEXITCODE -ne 0 -or !(Test-Path -LiteralPath $reviewProgram -PathType Leaf)) {
        throw 'Could not resolve the Python 3.13 executable for the Outskirt review exporter.'
    }
    $inputs.CYBERPUNK_REVIEW_EXPORTER = $reviewProgram
    $inspectorPaths = @(Join-Path $engineBin 'PhlosionSceneEdit.exe')
    if ((Split-Path -Leaf $engineBin) -eq 'qt-editor') {
        $inspectorPaths += Join-Path (Split-Path -LiteralPath $engineBin) 'PhlosionSceneEdit.exe'
    }
    $inputs.CYBERPUNK_COOKED_ASSET_INSPECTOR = $inspectorPaths |
        Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } | Select-Object -First 1
}
if ($preparedEnvironmentPath) {
    $inputs.PHLOSION_BATTLE_AUDIO_OUTPUT = '0'
    $inputs.PHLOSION_WEATHER_AUDIO_OUTPUT = '0'
    Write-PreparedJson $preparedEnvironmentPath $inputs
    Write-Host "Prepared project environment saved to $preparedEnvironmentPath"
    return
}
$names = @($inputs.Keys) + @('PHLOSION_EXPLORATION_AUTOMATION', 'PHLOSION_EXPLORATION_HANDSHAKE',
    'PHLOSION_BACKEND_SCREENSHOT_PATH', 'PHLOSION_BACKEND_SCREENSHOT_FRAME', 'PHLOSION_BATTLE_AUDIO_OUTPUT')
$previous = @{}
foreach ($name in $names) { $previous[$name] = [Environment]::GetEnvironmentVariable($name, 'Process') }
Push-Location $engineRoot
try {
    foreach ($name in $inputs.Keys) { [Environment]::SetEnvironmentVariable($name, $inputs[$name], 'Process') }
    # Explicit lighting/weather reviews retain their requested settings.
    # Ordinary launch runs the main station's day and weather cycles.
    $customEnvironment = @('EnvironmentPreset','WorldHour','DayLengthSeconds','WeatherPreset',
        'WeatherCycleSeconds','WeatherSeed','RainPreset','RainStyle','RainAudio','SkyReview','NightLightsPreview') |
        Where-Object { $PSBoundParameters.ContainsKey($_) }
    $arguments = @("--project=$project")
    if (!$useQt -or $Probe -or $PSBoundParameters.ContainsKey('Renderer')) {
        $arguments += "--renderer=$Renderer"
    }
    if (!$OpenSceneView) { $arguments += '--play-game-preview' }
    $arguments += "--game-aspect=$GameAspect"
    if ($Walkthrough) {
        $arguments += @('--game-preview=station-walkthrough', '--scene=fixture/scene')
    } elseif (!$useQt -or $Probe -or $ColosseumOutskirt -or $RainComparison -or $OutskirtBlockout -or
        $PSBoundParameters['OutskirtStation'] -or $StationSource -or $customEnvironment) {
        $sceneId = if ($ColosseumOutskirt) { 'outskirt/colosseum' }
            elseif ($RainComparison) { $RainComparison }
            elseif ($OutskirtBlockout -or $ProbeSceneSwitch -or $ProbeRainComparisons -or $customEnvironment) { 'fixture/scene' }
            else { (Get-Content -LiteralPath $project -Raw | ConvertFrom-Json).startup_scene.scene_id }
        $previewId = if ($ColosseumOutskirt) { 'colosseum-exploration' } else { 'exploration' }
        if ($sceneId.StartsWith('rain/')) { $previewId = $sceneId }
        $arguments += @("--game-preview=$previewId", "--scene=$sceneId")
    }
    if ($Probe) {
        $aspectName = $GameAspect.Replace(':', 'x')
        $output = Join-Path $projectRoot "artifacts/editor-setup/$Renderer-$aspectName"
        if ($ProbeOutputRoot) { $output = Join-Path ([IO.Path]::GetFullPath($ProbeOutputRoot)) "$Renderer-$aspectName" }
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
        if ($ProbeSceneSwitch -or $ProbeRainComparisons) {
            # Switching stops Play. Start in the same Scene view so GPU resource
            # comparisons do not mix Game HUD allocations with layout guides.
            $arguments = @($arguments | Where-Object { $_ -ne '--play-game-preview' -and $_ -notlike '--game-preview=*' })
        }
        if ($ProbeSceneSwitch) {
            $locationTrace = Join-Path $output 'locations.jsonl'
            [IO.File]::WriteAllText($locationTrace,'')
            [Environment]::SetEnvironmentVariable('PHLOSION_EDITOR_LOCATION_TRACE',$locationTrace,'Process')
            [Environment]::SetEnvironmentVariable('PHLOSION_BACKEND_SCREENSHOT_FRAME','30','Process')
            $initialScene = if ($ColosseumOutskirt) { 'outskirt/colosseum' } else { 'fixture/scene' }
            $otherScene = if ($ColosseumOutskirt) { 'fixture/scene' } else { 'outskirt/colosseum' }
            $arguments = @($arguments | Where-Object { $_ -ne '--frames=6' }) + @('--frames=32',
                "--open-scene-at=6:$otherScene", "--open-scene-at=12:$initialScene",
                "--open-scene-at=18:$otherScene", "--open-scene-at=24:$initialScene")
        }
        if ($ProbeRainComparisons) {
            $locationTrace = Join-Path $output 'locations.jsonl'
            [IO.File]::WriteAllText($locationTrace,'')
            [Environment]::SetEnvironmentVariable('PHLOSION_EDITOR_LOCATION_TRACE',$locationTrace,'Process')
            $sequence = @($rainComparisons.scenes.id) + @('rain/cp2077-heavy','rain/mix-heavy','rain/hybrid-heavy','rain/cp2077-heavy','fixture/scene','outskirt/colosseum','fixture/scene')
            $finalFrame = 6 * $sequence.Count + 5
            [Environment]::SetEnvironmentVariable('PHLOSION_BACKEND_SCREENSHOT_FRAME',"$finalFrame",'Process')
            $arguments = @($arguments | Where-Object { $_ -ne '--frames=6' }) + "--frames=$($finalFrame + 1)"
            for ($i=0; $i -lt $sequence.Count; ++$i) { $arguments += "--open-scene-at=$((1+$i)*6):$($sequence[$i])" }
        }
        $started = [DateTime]::UtcNow
        $ErrorActionPreference = 'Continue'
        try {
            & $editor @arguments *> $log
            $nativeExitCode = $LASTEXITCODE
        } finally { $ErrorActionPreference = 'Stop' }
        if ($nativeExitCode -ne 0) { throw "Editor probe exited $nativeExitCode; see $log" }
        if (Select-String -LiteralPath $log -SimpleMatch 'Requested editor renderer failed' -Quiet) {
            throw "Editor probe fell back from the requested renderer; see $log"
        }
        $expectedFiles = if ($ProbeSceneSwitch -or $ProbeRainComparisons) { @($locationTrace,$screenshot) } else { @($handshake,$screenshot) }
        foreach ($path in $expectedFiles) {
            if (-not (Test-Path -LiteralPath $path -PathType Leaf) -or
                (Get-Item -LiteralPath $path).LastWriteTimeUtc -lt $started) {
                throw "Missing or stale editor probe output: $path"
            }
        }
        if ($ProbeRainComparisons) {
            & py -3.13 (Join-Path $PSScriptRoot 'verify_rain_comparisons.py') $locationTrace --api $Renderer --launch-style $RainStyle --launch-audio $RainAudio --descriptor $project
            if ($LASTEXITCODE -ne 0) { throw "Rain comparison verification failed: $locationTrace" }
            return
        }
        # The station imports the field, Wes, Willie and four residents.
        $stationImports = 3 + 4
        if ($ProbeSceneSwitch) {
            $samples = @(Get-Content -LiteralPath $locationTrace | ForEach-Object { $_ | ConvertFrom-Json })
            $expectedScenes = @($initialScene,$otherScene,$initialScene,$otherScene,$initialScene)
            if ($samples.Count -ne 5) { throw "Expected five rendered locations: $locationTrace" }
            $stationProfile = Get-Content (Join-Path $stationRoot 'profile.json') -Raw | ConvertFrom-Json
            # From spawn the storefront adds four tubes, two freezer rows, three backbar rows and a rail.
            $stationRectangles = @($stationProfile.fixtures | Where-Object { $_.rectangle }).Count + 10
            $stationBounce = $null
            for ($i=0; $i -lt 5; ++$i) {
                $sample=$samples[$i]; $isStation=$expectedScenes[$i] -eq 'fixture/scene'
                if ($sample.scene -ne $expectedScenes[$i] -or $sample.api -ne $Renderer -or
                    $sample.resources.pending_scopes -ne 0 -or $sample.resources.allocation_failures -ne 0 -or
                    $sample.story_enabled -ne (!$isStation -and !$referenceSkipOpening) -or
                    $sample.interior_enabled -ne (!$isStation -and !$referenceSkipOpening) -or
                    @($sample.imports).Count -ne $(if ($isStation) {$stationImports} elseif ($referenceSkipOpening) {3} else {12}) -or
                    $sample.precipitation.environment_profile -ne $(if ($isStation) {$stationProfile.id} else {'legacy'}) -or
                    @($sample.environment.fixtures).Count -ne $(if ($isStation) {@($stationProfile.fixtures).Count} else {0})) {
                    throw "Scene switch content/resource mismatch at sample $i`: $locationTrace"
                }
                $hasStationWes = $sample.imports.identity -contains '989de225ccce5ebb'
                $hasReferenceWes = $sample.imports.identity -contains '2f6285bc5f71ef64'
                if ($hasStationWes -ne $isStation -or $hasReferenceWes -eq $isStation) {
                    throw "Wrong Wes model after switching scenes at sample $i in $locationTrace"
                }
                if ($isStation -and @($sample.imports.identity -eq $stationProfile.geometry_identity).Count -ne 1) {
                    throw "Station geometry mismatch: $locationTrace"
                }
                $rectangles=@($sample.environment.rect_lights)
                # The engine packs 16 rectangles with four light rows and three finite-source rows per slot.
                if ($rectangles.Count -ne (16 * 7)) { throw "Unexpected rectangle-light layout: $locationTrace" }
                $sourceCount=0
                for ($slot=0; $slot -lt 16; ++$slot) {
                    if ($rectangles[4*$slot][3] -gt 0) { ++$sourceCount }
                }
                if ($sourceCount -ne $(if ($isStation) {$stationRectangles} else {0})) {
                    throw "Scene retained stale or missing rectangular lights: $locationTrace"
                }
                $bounce=$sample.environment.diffuse_bounce
                if ($bounce.method -ne 'prepared-surface-six-axis-tetra' -or $bounce.enabled -ne $isStation) {
                    throw "Unexpected diffuse transport binding: $locationTrace"
                }
                if ($isStation) {
                    if ($bounce.scene_identity -notmatch '^[0-9a-f]{16}$' -or $bounce.probes -le 0 -or
                        $bounce.bricks -le 0 -or $bounce.surfels -le 0 -or $bounce.terrain_cells -le 0 -or
                        $bounce.immutable_bytes -le 0 -or $bounce.working_bytes -le 0) {
                        throw "Station diffuse transport is incomplete: $locationTrace"
                    }
                    $observedBounce = $bounce | ConvertTo-Json -Compress
                    if ($null -ne $stationBounce -and $observedBounce -cne $stationBounce) {
                        throw "Station diffuse transport changed after revisiting: $locationTrace"
                    }
                    $stationBounce = $observedBounce
                } elseif ($bounce.scene_identity -ne '' -or $bounce.probes -ne 0 -or $bounce.bricks -ne 0 -or
                    $bounce.surfels -ne 0 -or $bounce.terrain_cells -ne 0 -or
                    $bounce.immutable_bytes -ne 0 -or $bounce.working_bytes -ne 0) {
                    throw "Reference scene retained station diffuse transport: $locationTrace"
                }
                $observedStyle = if ($sample.precipitation.style) { $sample.precipitation.style } else { 'current' }
                if ($sample.comparison -or $observedStyle -ne $RainStyle -or
                    $sample.day_cycling -ne ($EnvironmentPreset -eq 'cycle') -or
                    $sample.weather_audio.source -ne $(if ($RainAudio -eq 'cp2077') {'cp2077-original-rain/v1'} else {'colosseum-rain-dance/v1'})) {
                    throw "Main/reference scene retained comparison settings: $locationTrace"
                }
                if (!$isStation -and @($sample.imports | Where-Object { $_.identity -eq '7b9777ac4dd0e70a' }).Count -ne 1) {
                    throw "Reference outdoor geometry missing: $locationTrace"
                }
                if ($i -ge 2 -and ($sample.resources.live_scopes -ne $samples[$i-2].resources.live_scopes -or
                    $sample.resources.payload_bytes -ne $samples[$i-2].resources.payload_bytes -or
                    ($sample.imports.identity -join ",") -ne ($samples[$i-2].imports.identity -join ","))) {
                    throw "Location resources did not stabilize: $locationTrace"
                }
            }
            if (($samples[0].imports.identity -join ",") -eq ($samples[1].imports.identity -join ",") -or
                $samples[-1].resources.reclaimed_bytes -le 0) { throw 'Locations did not replace and release their geometry' }
            Write-Host "PASS $Renderer same-session scene switching: $locationTrace"
            return
        }
        $state = Get-Content -LiteralPath $handshake -Raw | ConvertFrom-Json
        if ($state.api -ne $Renderer -or $state.host -ne 'editor') {
            throw "Editor probe used $($state.api)/$($state.host), requested $Renderer/editor; see $output/editor.log"
        }
        if ($state.schema -ne 'phlosion-outskirt-encounter-v1' -or
            $state.mode -ne 'overworld' -or @($state.imports).Count -ne $(if ($OutskirtStation) { $stationImports } elseif ($SkipOpening) { 3 } else { 12 }) -or
            $state.exploration.case -ne 'outskirt-encounter' -or
            $state.exploration.can_interact -or $state.exploration.world_map.phase -ne 'field') {
            throw "Outskirt overworld did not load Wes and Willie away from interaction range: $handshake"
        }
        if ($OutskirtStation) {
            $profile = Get-Content -LiteralPath $paths.OutdoorProfile -Raw | ConvertFrom-Json
            if ($state.animation.model -ne $stationWes.model -or $state.animation.base_clip_name -ne 'Idle' -or
                $state.animation.hair_wind.guided_feathers -ne 3529 -or $state.animation.hair_wind.guides.Count -ne 8 -or
                !$state.animation.cloth -or $state.animation.cloth.peak_pin_error_m -ne 0) {
                throw "Station player model, locomotion, hair or cloth mismatch: $handshake"
            }
            if (@($state.imports.identity -eq $profile.geometry_identity).Count -ne 1 -or
                $state.precipitation.environment_profile -ne $profile.id -or
                @($state.environment.fixtures).Count -ne @($profile.fixtures).Count) {
                throw "Default launch did not load the detailed station and fixtures: $handshake"
            }
            $observedStyle = if ($state.precipitation.style) { $state.precipitation.style } else { 'current' }
            if (!$RainComparison -and ($observedStyle -ne $RainStyle -or
                $state.weather_audio.source -ne $(if ($RainAudio -eq 'cp2077') {'cp2077-original-rain/v1'} else {'colosseum-rain-dance/v1'}))) {
                throw "Default launch used unexpected rain visuals/audio: $handshake"
            }
        }
        Write-Host "PASS $Renderer editor probe: $screenshot"
    } else {
        foreach ($name in @('PHLOSION_EXPLORATION_AUTOMATION', 'PHLOSION_EXPLORATION_HANDSHAKE',
                'PHLOSION_BACKEND_SCREENSHOT_PATH', 'PHLOSION_BACKEND_SCREENSHOT_FRAME')) {
            [Environment]::SetEnvironmentVariable($name, $null, 'Process')
        }
        [Environment]::SetEnvironmentVariable('PHLOSION_BATTLE_AUDIO_OUTPUT', '1', 'Process')
        if ($useQt) { $arguments += $QtEditorArguments }
        if ($Detached) {
            $start = @{
                FilePath = $editor
                WorkingDirectory = $engineRoot
                ArgumentList = @($arguments | ForEach-Object { '"' + $_ + '"' })
            }
            if ($useQt) { $start.NoNewWindow = $true }
            if ($DetachedLogDirectory) {
                [void][IO.Directory]::CreateDirectory($DetachedLogDirectory)
                $stamp = [DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff')
                $log = Join-Path $DetachedLogDirectory ("cyberpunk-launch-$stamp-" + [Guid]::NewGuid().ToString('N'))
                $start.RedirectStandardOutput = "$log.stdout.log"
                $start.RedirectStandardError = "$log.stderr.log"
            }
            Start-Process @start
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
