[CmdletBinding()]
param(
    [ValidateSet('Debug','RelWithDebInfo','Release')][string]$Configuration = 'RelWithDebInfo',
    [ValidateSet('vulkan','d3d12')][string]$OnlyRenderer = '',
    [ValidateSet('legacy','noon','dawn','sunset','night','cycle')][string]$OnlyPreset = '',
    [ValidateSet('runtime','editor')][string]$OnlyHost = '',
    [ValidateSet('16x9','21x9')][string]$OnlyAspect = '',
    [ValidateSet('clear','cloudy','overcast','cycle')][string]$WeatherPreset = 'clear',
    [ValidateRange(1,86400)][double]$WeatherCycleSeconds = 180,
    [uint32]$WeatherSeed = 417,
    [ValidateSet('cycle','light','steady','heavy')][string]$RainPreset = 'steady',
    [ValidateSet('current','cp2077','cp2077-v2','cp2077-v3','cp2077-v4','hybrid-experiment')][string]$RainStyle = 'current',
    [switch]$SkipIntermediateDraws,
    [string]$RuntimeExecutable = '',
    [string]$VfxLibraryRoot,
    [string]$EditorExecutable = '',
    [switch]$LegacyEditor,
    [string]$EditorProjectFile = '',
    [string]$OutputRoot = '',
    [switch]$Calibration,
    [switch]$SkyOnly,
    [switch]$ScriptedBattle,
    [switch]$Battle,
    [switch]$Interior,
    [switch]$OutskirtBlockout,
    [switch]$OutskirtStation,
    [Alias('StationEncounter')][string]$BlockoutEncounter,
    [string]$OutdoorProfilePath,
    [string]$RulesOverride,
    [switch]$NightLightCalibration,
    [switch]$NightLightsPreview,
    [switch]$DisableNightLights,
    [switch]$UseLtcRectLights,
    [switch]$UsePcfLocalShadows,
    [switch]$DisableBloom,
    [switch]$DisableSceneRadiance,
    [switch]$DisableDirectionalShadows,
    [switch]$DisableLocalShadows,
    [switch]$DisableStaticShadowCache,
    [switch]$RefreshStaticShadowCache,
    [switch]$DisableShadowCulling,
    [switch]$DisableDiffuseBounce,
    [switch]$DisableLocalHaze,
    [switch]$DisablePlanarReflections,
    [switch]$DisableContactVisibility,
    [switch]$LegacyContactVisibility,
    [switch]$DisableContactHistory,
    [switch]$DisableScreenReflections,
    [switch]$DisableLocalReflections,
    [switch]$DisableReflectionResponse,
    [switch]$DisableLocalReflectedNpc,
    [switch]$DisableReflectedPlayer,
    [switch]$DisableCloudLayers,
    [switch]$DisableRain,
    [switch]$DisableSurfaceWeather,
    [switch]$DisablePuddles,
    [ValidateRange(0,60)][double]$WetnessReviewSeconds = 0,
    [switch]$WeatherAudioOutput,
    [switch]$CaptureWeatherAudio,
    [ValidateSet('','opaque','caster-off','receiver-off','masked','skinned','blend','unlit')][string]$ShadowCalibration='',
    [ValidateSet('','diffuse','specular','rotated','back','off','shadow')][string]$RectLightCalibration='',
    [ValidateSet('','pink','blue','both','off','metal','metal-off','blocked','outside')][string]$DiffuseCalibration='',
    [string]$ReplayPath = '',
    [double]$CameraPitch = 0.08,
    [double]$CameraYaw = 0,
    [double]$CameraDistance = 7,
    [double]$WorldHour = -1,
    [switch]$Performance,
    [switch]$PerformanceDiagnostics,
    [switch]$FullHdCapture,
    [double]$CycleSeconds = 120,
    [ValidateRange(5,10000)][int]$CaptureFrame = 24
)
$ErrorActionPreference = 'Stop'
if ($PerformanceDiagnostics -and -not $Performance) { throw '-PerformanceDiagnostics requires -Performance' }
if ($Performance -and $SkipIntermediateDraws) { throw 'Performance requires every draw' }
if ($Battle -and $SkipIntermediateDraws) { throw 'Battle captures require every exploration and battle draw' }
if ($SkipIntermediateDraws -and !$DisableRain -and $WeatherPreset -ne 'clear') {
    throw 'Drop-contact rain requires every draw to retain splash lifetimes'
}
if ($Performance -and $OnlyHost -ne 'runtime') { throw '-Performance measures a 1920x1080 runtime surface; use -OnlyHost runtime' }
if ($Performance -and $OnlyAspect -eq '21x9') { throw '-Performance requires the 16x9 surface' }
if ($FullHdCapture -and ($OnlyHost -ne 'runtime' -or $OnlyAspect -eq '21x9')) { throw '-FullHdCapture requires the 16x9 runtime surface' }
$projectRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
. (Join-Path $PSScriptRoot 'CyberpunkContent.ps1')
$pathOptions = @{VfxLibraryRoot=$VfxLibraryRoot}
if ($OutskirtStation -and $OutskirtBlockout) { throw 'Choose one outdoor preview' }
if ($OutskirtStation) { $OutskirtBlockout=$true }
if ($OutskirtBlockout) {
    if ($Interior -or $Calibration -or $SkyOnly) { throw 'Blockout captures require its authored outdoor scene' }
    $previewRoot = if ($OutskirtStation) { '.phlosion/outskirt-station/v1' } else { '.phlosion/outskirt-blockout/v1' }
    $pathOptions.BlockoutRoot = Join-Path $projectRoot $previewRoot
}
$paths = Get-CyberpunkContentPaths -ProjectRoot $projectRoot -Configuration $Configuration @pathOptions
if (!$RuntimeExecutable) { $RuntimeExecutable=Join-Path $projectRoot "build/$Configuration/CyberpunkRuntime.exe" }
if (!$EditorProjectFile) { $EditorProjectFile=Join-Path $projectRoot 'phlosion.project.json' }
if ($OnlyHost -ne 'editor') { $RuntimeExecutable=(Resolve-Path -LiteralPath $RuntimeExecutable).Path }
if ($OnlyHost -ne 'runtime') {
    if (!$EditorExecutable) {
        $EditorExecutable = Join-Path $paths.EngineRoot $(if ($LegacyEditor) {
            "build-presentation/$Configuration/PhlosionEditor.exe"
        } else {
            "build/$Configuration/qt-editor/PhlosionQtEditor.exe"
        })
    }
    $EditorExecutable = (Resolve-Path -LiteralPath $EditorExecutable).Path
    $EditorProjectFile = (Resolve-Path -LiteralPath $EditorProjectFile).Path
}
if ($BlockoutEncounter) {
    if (!$OutskirtBlockout) { throw '-BlockoutEncounter requires -OutskirtBlockout' }
    $paths.EncounterScene = (Resolve-Path -LiteralPath $BlockoutEncounter).Path
}
$output = if ($OutputRoot) { $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot) } else { Join-Path $projectRoot 'artifacts/sky-weather' }
New-Item -ItemType Directory -Force -Path $output | Out-Null
if ($Battle -and ($Calibration -or $SkyOnly -or $Interior)) { throw '-Battle requires the outdoor encounter' }
if ($ShadowCalibration -and -not $Calibration) { throw '-ShadowCalibration requires -Calibration' }
if ($RectLightCalibration -and -not $Calibration) { throw '-RectLightCalibration requires -Calibration' }
if ($DiffuseCalibration -and -not $Calibration) { throw '-DiffuseCalibration requires -Calibration' }
if ($NightLightCalibration -and -not $Calibration) { throw '-NightLightCalibration requires -Calibration' }
if (-not $PSBoundParameters.ContainsKey('CaptureFrame')) {
    if ($Performance) { $CaptureFrame=240 }
    elseif ($Battle) { $CaptureFrame=120 }
}
if ($Performance -and $CaptureFrame -lt 240) { throw '-Performance requires at least 240 frames for the warm timing window' }
if (-not $ReplayPath) {
    $replayName = if ($OnlyRenderer) { "empty-replay-$OnlyRenderer.json" } else { 'empty-replay.json' }
    $ReplayPath = Join-Path $output $replayName
    if ($Battle) {
        $replay = Get-Content (Join-Path $projectRoot 'tests/outskirt_encounter_controls_replay.json') -Raw | ConvertFrom-Json
        # This capture walks into the encounter. The controller probe in the
        # controls replay can open the field menu when the device is selected.
        $replay.events = @($replay.events | Where-Object { $_.type -eq 'key' -and $_.frame -lt 70 })
        $replay | ConvertTo-Json -Depth 8 | Set-Content -Encoding UTF8 -LiteralPath $ReplayPath
    } else { '{"schema":"phlosion-sdl-replay-v1","events":[]}' | Set-Content -LiteralPath $ReplayPath }
}
$ReplayPath = (Resolve-Path -LiteralPath $ReplayPath).Path
$inputs = Get-CyberpunkBattleEnvironment -Paths $paths -BattleRules:(!$ScriptedBattle)
$inputs.PHLOSION_FIELD_UI_ROOT = if ($env:PHLOSION_FIELD_UI_ROOT) { $env:PHLOSION_FIELD_UI_ROOT } else { $paths.FieldUiRoot }
$inputs.PHLOSION_FIELD_PROFILE_JSON = if ($env:PHLOSION_FIELD_PROFILE_JSON) {
    $env:PHLOSION_FIELD_PROFILE_JSON
} else {
    Join-Path $projectRoot 'config/scenes/outskirt_field_menu.json'
}
if ($OutdoorProfilePath) { $inputs.PHLOSION_OUTDOOR_PROFILE_JSON = (Resolve-Path -LiteralPath $OutdoorProfilePath).Path }
if ($RulesOverride) { $inputs.PHLOSION_BATTLE_RULES_JSON = (Resolve-Path -LiteralPath $RulesOverride).Path }
$inputs.PHLOSION_EXPLORATION_CASE = if ($Calibration -or $SkyOnly) { 'walk' } else { 'outskirt-encounter' }
$inputs.PHLOSION_OUTSKIRT_LOCATION = if ($OutskirtStation) { 'station' } elseif ($OutskirtBlockout) { 'blockout' } else { 'colosseum' }
$inputs.PHLOSION_EDITOR_LOCATIONS_JSON = $null
$inputs.PHLOSION_EDITOR_LOCATION_TRACE = $null
$inputs.PHLOSION_EXPLORATION_AUTOMATION = '1'
$inputs.PHLOSION_ENVIRONMENT_CALIBRATION = if ($SkyOnly) { 'sky' } elseif ($Calibration) { '1' } else { '0' }
$inputs.PHLOSION_NIGHT_LIGHT_CALIBRATION = if ($NightLightCalibration) { '1' } else { '0' }
$inputs.PHLOSION_RECT_LIGHT_CALIBRATION = $RectLightCalibration
$inputs.PHLOSION_DIFFUSE_PROBE_CALIBRATION = $DiffuseCalibration
$inputs.PHLOSION_ENABLE_NIGHT_LIGHTS = if ($NightLightsPreview) { '1' } else { '0' }
$inputs.PHLOSION_DISABLE_NIGHT_LIGHTS = if ($DisableNightLights) { '1' } else { '0' }
$inputs.PHLOSION_USE_LTC_RECT_LIGHTS = if ($UseLtcRectLights) { '1' } else { '0' }
$inputs.PHLOSION_USE_PCF_LOCAL_SHADOWS = if ($UsePcfLocalShadows) { '1' } else { '0' }
$inputs.PHLOSION_DISABLE_SCENE_RADIANCE = if ($DisableSceneRadiance) { '1' } else { '0' }
$inputs.PHLOSION_DISABLE_BLOOM = if ($DisableBloom) { '1' } else { '0' }
$inputs.PHLOSION_DISABLE_DIRECTIONAL_SHADOWS = if ($DisableDirectionalShadows) { '1' } else { '0' }
$inputs.PHLOSION_DISABLE_LOCAL_SHADOWS = if ($DisableLocalShadows) { '1' } else { '0' }
$inputs.PHLOSION_DISABLE_STATIC_SHADOW_CACHE = if ($DisableStaticShadowCache) { '1' } else { '0' }
$inputs.PHLOSION_REFRESH_STATIC_SHADOW_CACHE = if ($RefreshStaticShadowCache) { '1' } else { '0' }
$inputs.PHLOSION_DISABLE_SHADOW_CULLING = if ($DisableShadowCulling) { '1' } else { '0' }
$inputs.PHLOSION_DISABLE_DIFFUSE_BOUNCE = if ($DisableDiffuseBounce) { '1' } else { '0' }
$inputs.PHLOSION_DISABLE_PLANAR_REFLECTIONS = if ($DisablePlanarReflections) { '1' } else { '0' }
$inputs.PHLOSION_DISABLE_CONTACT_VISIBILITY = if ($DisableContactVisibility) { '1' } else { '0' }
$inputs.PHLOSION_LEGACY_CONTACT_VISIBILITY = if ($LegacyContactVisibility) { '1' } else { '0' }
$inputs.PHLOSION_DISABLE_CONTACT_HISTORY = if ($DisableContactHistory) { '1' } else { '0' }
$inputs.PHLOSION_DISABLE_SCREEN_REFLECTIONS = if ($DisableScreenReflections) { '1' } else { '0' }
$inputs.PHLOSION_DISABLE_LOCAL_REFLECTIONS = if ($DisableLocalReflections) { '1' } else { '0' }
$inputs.CYBERPUNK_DISABLE_REFLECTION_RESPONSE = if ($DisableReflectionResponse) { '1' } else { '0' }
$inputs.PHLOSION_DISABLE_LOCAL_REFLECTED_NPC = if ($DisableLocalReflectedNpc) { '1' } else { '0' }
$inputs.PHLOSION_DISABLE_REFLECTED_PLAYER = if ($DisableReflectedPlayer) { '1' } else { '0' }
$inputs.PHLOSION_DISABLE_LOCAL_HAZE = if ($DisableLocalHaze) { '1' } else { '0' }
$inputs.PHLOSION_DISABLE_CLOUD_LAYERS = if ($DisableCloudLayers) { '1' } else { '0' }
$inputs.PHLOSION_DISABLE_RAIN = if ($DisableRain) { '1' } else { '0' }
$inputs.PHLOSION_DISABLE_SURFACE_WEATHER = if ($DisableSurfaceWeather) { '1' } else { '0' }
$inputs.PHLOSION_DISABLE_PUDDLES = if ($DisablePuddles) { '1' } else { '0' }
$inputs.PHLOSION_WORLD_WETNESS_REVIEW_SECONDS = $WetnessReviewSeconds.ToString([Globalization.CultureInfo]::InvariantCulture)
$inputs.PHLOSION_WEATHER_AUDIO_OUTPUT = if ($WeatherAudioOutput) { '1' } else { '0' }
$inputs.PHLOSION_WEATHER_AUDIO_CAPTURE = $null
$inputs.PHLOSION_SHADOW_CALIBRATION = $ShadowCalibration
$inputs.PHLOSION_BATTLE_AUDIO_OUTPUT = '0'
$inputs.PHLOSION_WORLD_ENVIRONMENT_TRACE = '1'
$inputs.PHLOSION_BATTLE_PERFORMANCE_TRACE = if ($Performance) { '1' } else { '0' }
$inputs.PHLOSION_BATTLE_PERFORMANCE_DEFERRED = if ($Performance) { '1' } else { '0' }
$inputs.PHLOSION_BATTLE_PERFORMANCE_DIAGNOSTICS = if ($PerformanceDiagnostics) { '1' } else { '0' }
$inputs.PHLOSION_BATTLE_SKIP_ARRIVAL = '1'
$inputs.PHLOSION_BATTLE_CAPTURE_WITHOUT_OVERLAY = if ($Battle) { '1' } else { '0' }
$inputs.PHLOSION_WORLD_HOUR = $WorldHour.ToString([Globalization.CultureInfo]::InvariantCulture)
$inputs.PHLOSION_EXPLORATION_CAMERA_PITCH = $CameraPitch.ToString([Globalization.CultureInfo]::InvariantCulture)
$inputs.PHLOSION_EXPLORATION_CAMERA_YAW = $CameraYaw.ToString([Globalization.CultureInfo]::InvariantCulture)
$inputs.PHLOSION_EXPLORATION_CAMERA_DISTANCE = $CameraDistance.ToString([Globalization.CultureInfo]::InvariantCulture)
$inputs.PHLOSION_WORLD_CYCLE_SECONDS = $CycleSeconds.ToString([Globalization.CultureInfo]::InvariantCulture)
$inputs.PHLOSION_WORLD_WEATHER = $WeatherPreset
$inputs.PHLOSION_RAIN_PRESET = $RainPreset
$inputs.PHLOSION_RAIN_STYLE = $RainStyle
$inputs.PHLOSION_WORLD_WEATHER_CYCLE_SECONDS = $WeatherCycleSeconds.ToString([Globalization.CultureInfo]::InvariantCulture)
$inputs.PHLOSION_WORLD_WEATHER_SEED = $WeatherSeed.ToString([Globalization.CultureInfo]::InvariantCulture)
$inputs.PHLOSION_OUTSKIRT_STORY_JSON = if ($Interior) { $paths.StoryScene } else { $null }
$inputs.PHLOSION_OUTSKIRT_STORY_ROOT = if ($Interior) { $paths.StoryRoot } else { $null }
$inputs.PHLOSION_OUTSKIRT_INTERIOR_JSON = if ($Interior) { $paths.InteriorScene } else { $null }
$inputs.PHLOSION_OUTSKIRT_INTERIOR_ROOT = if ($Interior) { $paths.InteriorRoot } else { $null }
$inputs.PHLOSION_EXPLORATION_CAPTURE_DRAW_FROM = if ($SkipIntermediateDraws) { [string][Math]::Max(0,$CaptureFrame-4) } else { '0' }
# Battle draw skipping uses time since encounter activation, not the host capture frame.
$inputs.PHLOSION_BATTLE_CAPTURE_FAST_FORWARD_UNTIL = '0'
$inputs.PHLOSION_BACKEND_SCREENSHOT_DEFER = '0'
$names = @($inputs.Keys) + @('PHLOSION_WORLD_ENVIRONMENT','PHLOSION_EXPLORATION_API',
    'PHLOSION_EXPLORATION_HANDSHAKE','PHLOSION_BACKEND_SCREENSHOT_PATH','PHLOSION_BACKEND_SCREENSHOT_FRAME')
$previous = @{}
foreach ($name in $names) { $previous[$name]=[Environment]::GetEnvironmentVariable($name,'Process') }
try {
    foreach ($name in $inputs.Keys) { [Environment]::SetEnvironmentVariable($name,$inputs[$name],'Process') }
    $apis = if ($OnlyRenderer) { @($OnlyRenderer) } else { @(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1")) }
    $hosts = if ($OnlyHost) { @($OnlyHost) } else { @('runtime','editor') }
    $aspects = if ($OnlyAspect) { @($OnlyAspect) } elseif ($Performance -or $FullHdCapture) { @('16x9') } else { @('16x9','21x9') }
    $presets = if ($OnlyPreset) { @($OnlyPreset) } else { @('noon','sunset','night') }
    Push-Location $paths.EngineRoot
    try {
        foreach ($preset in $presets) { foreach ($aspect in $aspects) { foreach ($api in $apis) { foreach ($hostName in $hosts) {
            $label="$aspect-$preset-$api-$hostName"
            $env:PHLOSION_WEATHER_AUDIO_CAPTURE = if ($CaptureWeatherAudio) { Join-Path $output "$label.wav" } else { $null }
            $png=Join-Path $output "$label.png"; $state=Join-Path $output "$label.json"; $log=Join-Path $output "$label.log"
            $frame=$CaptureFrame+[int]($hostName -eq 'editor' -and $LegacyEditor)
            $width=if ($Performance -or $FullHdCapture) { 1920 } elseif ($aspect -eq '21x9') { 840 } else { 832 }; $height=if ($Performance -or $FullHdCapture) { 1080 } elseif ($aspect -eq '21x9') { 360 } else { 468 }
            $env:PHLOSION_WORLD_ENVIRONMENT=$preset
            $env:PHLOSION_EXPLORATION_API=$api
            $env:PHLOSION_EXPLORATION_HANDSHAKE=$state
            $env:PHLOSION_BACKEND_SCREENSHOT_PATH=$png
            $env:PHLOSION_BACKEND_SCREENSHOT_FRAME="$frame"
            $started=[DateTime]::UtcNow
            $ErrorActionPreference='Continue'
            try {
                if ($hostName -eq 'runtime') {
                    & $RuntimeExecutable "--api=$api" "--case=$($inputs.PHLOSION_EXPLORATION_CASE)" '--hidden' `
                        "--frames=$($frame+1)" "--width=$width" "--height=$height" "--input-replay=$ReplayPath" "--handshake=$state" *> $log
                } else {
                    $editorArguments = @("--project=$EditorProjectFile", "--renderer=$api", '--hidden',
                        "--state-directory=$output/editor-state-$label", '--fixed-delta=0.016666667',
                        "--frames=$($frame+1)", '--scene=fixture/scene', '--game-preview=exploration',
                        '--play-game-preview', "--game-aspect=$($aspect.Replace('x',':'))")
                    if (!$LegacyEditor) { $editorArguments += "--viewport-size=$($width)x$height" }
                    if ($ReplayPath) { $editorArguments += "--input-replay=$ReplayPath" }
                    & $EditorExecutable @editorArguments *> $log
                }
                $nativeExit=$LASTEXITCODE
            } finally { $ErrorActionPreference='Stop' }
            if ($nativeExit -ne 0) { throw "$label exited $nativeExit; see $log" }
            foreach ($file in @($png,$state)) {
                if (-not (Test-Path -LiteralPath $file -PathType Leaf) -or (Get-Item -LiteralPath $file).LastWriteTimeUtc -lt $started) { throw "Missing/stale $label output: $file" }
            }
            $capture=Get-Content -LiteralPath $state -Raw | ConvertFrom-Json
            if ($capture.api -ne $api -or $capture.host -ne $hostName) { throw "$label renderer/host mismatch" }
            if ($capture.environment.enabled -and ((-not $NightLightsPreview -and -not $OutskirtBlockout) -or $DisableNightLights)) {
                # packWorldPointLights keeps channel masks even when every radius is zero.
                $points = $capture.environment.point_lights
                if ($points.Count -ne 20) { throw "$label unexpected point light packet" }
                for ($row = 0; $row -lt $points.Count; ++$row) {
                    $values = $points[$row]
                    if ($values.Count -ne 4) { throw "$label malformed point light row $row" }
                    $mask = $row -in 1,3,5,7
                    if ($values[0] -ne 0 -or $values[1] -ne 0 -or $values[2] -ne 0 -or
                        (-not $mask -and $values[3] -ne 0)) {
                        throw "$label retained unplaced local lights in row $row"
                    }
                }
            }
            if ($preset -ne 'legacy' -and -not $capture.exploration.interior.inside -and -not $capture.environment.enabled) { throw "$label did not enable environment lighting" }
            if ($Battle -and $capture.mode -ne 'battle') { throw "$label did not enter battle" }
            Write-Host "PASS capture $label"
        } } } }
    } finally { Pop-Location }
} finally {
    foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name,$previous[$name],'Process') }
}
if (-not $OutskirtBlockout -and $WeatherPreset -eq 'clear' -and -not $OnlyPreset -and -not $OnlyRenderer -and -not $OnlyHost -and -not $OnlyAspect -and -not $Performance) {
    $ErrorActionPreference='Continue'
    try {
        $oracle = if ($Battle) { 'verify_sky_weather_battle.py' } else { 'verify_sky_weather.py' }
        & py -3.13 (Join-Path $PSScriptRoot $oracle) $output
        $verifyExit=$LASTEXITCODE
    }
    finally { $ErrorActionPreference='Stop' }
    if ($verifyExit -ne 0) { throw 'Sky/weather expected-content verification failed' }
}
