[CmdletBinding()]
param(
    [ValidateSet('Debug', 'RelWithDebInfo', 'Release')][string]$Configuration = 'RelWithDebInfo',
    [ValidateSet('', 'd3d12', 'vulkan')][string]$OnlyRenderer = '',
    [ValidateSet('', 'low', 'medium', 'high', 'ultra')][string]$GraphicsQuality = '',
    [ValidateSet('Game', 'Scene', 'Walkthrough')][string]$View = 'Game',
    [int]$Repetitions = 2,
    [string]$OutputRoot = '',
    [string]$QtEditorExecutable = '',
    [string]$VfxLibraryRoot,
    [switch]$PhaseCpuTime,
    [switch]$SerialBattleVfx,
    [switch]$InlineBattleVfx,
    [switch]$SeparateRainCover,
    [switch]$EagerBattlePreparation
)

$ErrorActionPreference = 'Stop'
if ($Repetitions -lt 1) { throw 'Repetitions must be positive.' }
if ($SerialBattleVfx -and $InlineBattleVfx) { throw 'Choose one Battle VFX timing configuration.' }
if ($View -eq 'Walkthrough' -and $EagerBattlePreparation) { throw 'Walkthrough measures deferred battle setup only.' }
$expectedView = if ($View -eq 'Walkthrough') { 'Game' } else { $View }
$root = Split-Path -Parent $PSScriptRoot
. (Join-Path $PSScriptRoot 'CyberpunkContent.ps1')
$paths = Get-CyberpunkContentPaths -ProjectRoot $root -Configuration $Configuration -VfxLibraryRoot $VfxLibraryRoot
$editor = if ($QtEditorExecutable) {
    (Resolve-Path -LiteralPath $QtEditorExecutable).Path
} else {
    Join-Path $paths.EngineRoot "build/$Configuration/qt-editor/PhlosionQtEditor.exe"
}
$plugin = Join-Path $root "build/$Configuration/CyberpunkEditorPlugin.dll"
$stagedPlugin = Join-Path $paths.PluginDirectory 'CyberpunkEditorPlugin.dll'
$editorHash = (Get-FileHash -LiteralPath $editor).Hash
$pluginHash = (Get-FileHash -LiteralPath $plugin).Hash
$battleVfxHash = (Get-FileHash -LiteralPath $paths.GamePlugin).Hash
$rendererList = Join-Path $PSScriptRoot 'Get-ProjectRenderers.ps1'
if ($OnlyRenderer) {
    & $rendererList -Requested $OnlyRenderer
    $apis = @($OnlyRenderer)
} else {
    $apis = @(& $rendererList | Where-Object { $_ -in @('d3d12', 'vulkan') })
}
if (!$apis.Count) { throw 'The project has no Qt renderer to measure.' }
if (!$OutputRoot) {
    $stamp = [DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss-fff')
    $OutputRoot = Join-Path $root "artifacts/editor-startup/$stamp"
}
$output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputRoot)
if (Test-Path -LiteralPath $output) { throw "Choose a new output folder. $output already exists." }
[void][IO.Directory]::CreateDirectory($output)

function Read-EditorTiming([string]$Log, [string]$Prefix) {
    $line = Get-Content -LiteralPath $Log | Where-Object { $_.StartsWith($Prefix) } | Select-Object -First 1
    if (!$line) { throw "The editor did not report $Prefix in $Log" }
    return $line.Substring($Prefix.Length) | ConvertFrom-Json
}

$traceSettings = @{
    PHLOSION_EDITOR_LOAD_TIMINGS = '1'
    PHLOSION_BATTLE_PERFORMANCE_TRACE = '1'
    PHLOSION_BATTLE_PERFORMANCE_DEFERRED = '1'
    PHLOSION_BATTLE_PERFORMANCE_DIAGNOSTICS = if ($PhaseCpuTime) { '1' } else { '0' }
    PHLOSION_BATTLE_VFX_SERIAL_PREWARM = if ($SerialBattleVfx) { '1' } else { '0' }
    PHLOSION_BATTLE_VFX_INLINE_PREWARM = if ($InlineBattleVfx) { '1' } else { '0' }
    PHLOSION_FORCE_SEPARATE_RAIN_COVER = if ($SeparateRainCover) { '1' } else { '0' }
    PHLOSION_CYBERPUNK_EAGER_BATTLE_PREPARATION = if ($EagerBattlePreparation) { '1' } else { '0' }
}
$previousTrace = @{}
$runs = [System.Collections.Generic.List[object]]::new()
Push-Location $root
try {
    foreach ($key in $traceSettings.Keys) {
        $previousTrace[$key] = [Environment]::GetEnvironmentVariable($key, 'Process')
        [Environment]::SetEnvironmentVariable($key, $traceSettings[$key], 'Process')
    }
    foreach ($api in $apis) {
        foreach ($repetition in 1..$Repetitions) {
            $name = "$api-$repetition"
            $metrics = Join-Path $output "$name.json"
            $log = Join-Path $output "$name.log"
            $workspace = Join-Path $output "$name-workspace"
            $options = @{
                Configuration = $Configuration; SkipBuild = $true; Renderer = $api; QtEditorExecutable = $editor
                VfxLibraryRoot = $paths.VfxLibraryRoot
                GraphicsQuality = $GraphicsQuality
                EnvironmentPreset = 'noon'; WeatherPreset = 'clear'; MuteWeatherAudio = $true
                Walkthrough = $View -eq 'Walkthrough'
                OpenSceneView = $View -eq 'Scene'
                QtEditorArguments = @('--hidden', '--viewport-size=1280x720', '--frames=8', '--fixed-delta=0.016666667',
                    "--metrics-output=$metrics", "--state-directory=$workspace")
            }
            $clock = [Diagnostics.Stopwatch]::StartNew()
            & (Join-Path $PSScriptRoot 'Launch-Editor.ps1') @options *> $log
            $clock.Stop()
            $data = Get-Content -LiteralPath $metrics -Raw | ConvertFrom-Json
            $first = $data.startup.first_present
            if ($data.schema -ne 'phlosion-editor-baseline-metrics-v1' -or !$data.capture.hidden -or
                $data.project.id -ne 'pokemon-cyberpunk' -or $data.renderer.backend -ne $api -or
                ($View -eq 'Walkthrough' -and $data.capture.game_preview -ne 'station-walkthrough') -or
                ($View -eq 'Game' -and $data.capture.game_preview -ne 'exploration') -or
                $first.view -ne $expectedView -or $first.scene -ne 'fixture/scene' -or $first.width -ne 1280 -or
                $first.height -ne 720 -or $first.elapsed_ms -le 0 -or $first.elapsed_ms -gt $clock.Elapsed.TotalMilliseconds) {
                throw "Unexpected project or first-frame timing. See $metrics"
            }
            $location = Read-EditorTiming $log '[Cyberpunk Editor] Location load timing '
            $prewarm = Read-EditorTiming $log '[Cyberpunk Editor] Scene prewarm timing '
            $gamePreparation = if ($location.battle_deferred -and $View -eq 'Game') {
                Read-EditorTiming $log '[Cyberpunk Editor] Game preparation timing '
            }
            if ($location.scene -ne $first.scene -or $prewarm.scene -ne $first.scene -or
                $location.total_ms -le 0 -or $prewarm.total_ms -le 0 -or
                $location.total_ms -gt $data.startup.project_runtime_open_ms -or $prewarm.total_ms -gt $data.startup.scene_prewarm_ms -or
                (Get-FileHash -LiteralPath $stagedPlugin).Hash -ne $pluginHash -or
                (Get-FileHash -LiteralPath $editor).Hash -ne $editorHash -or
                (Get-FileHash -LiteralPath $paths.GamePlugin).Hash -ne $battleVfxHash) {
                throw "The startup evidence or native build changed during $name. See $log"
            }
            $battlePrefix = '[BattlePerformance] '
            $battleTimings = @(Get-Content -LiteralPath $log | Where-Object { $_.StartsWith($battlePrefix) } |
                ForEach-Object { $_.Substring($battlePrefix.Length) | ConvertFrom-Json } | Where-Object tick -eq -1)
            $cookedBattle = [bool]($battleTimings | Where-Object stage -eq 'load-battle')
            if ($cookedBattle -ne ($View -eq 'Game' -or $EagerBattlePreparation) -or
                [bool]$location.battle_deferred -eq $EagerBattlePreparation -or
                ($gamePreparation -and ($gamePreparation.scene -ne $first.scene -or $gamePreparation.total_ms -le 0 -or
                 $gamePreparation.total_ms -gt $data.startup.game_preview_start_ms))) {
                throw "The startup did not report the expected battle preparation. See $log"
            }
            $runs.Add([ordered]@{
                renderer = $api; repetition = $repetition; launcher_and_run_ms = $clock.Elapsed.TotalMilliseconds
                startup = $data.startup; location = $location; prewarm = $prewarm; battle_timings = $battleTimings
                game_preparation = $gamePreparation
                gpu = $data.renderer.gpu_name
            })
            Write-Host ('{0} run {1} submitted the first {2} frame in {3:F2} s.' -f $api, $repetition, $View, ($first.elapsed_ms / 1000))
        }
    }
    [ordered]@{
        schema = 'cyberpunk-qt-startup-benchmark-v1'; configuration = $Configuration
        editor_sha256 = $editorHash; game_plugin_sha256 = $pluginHash
        battle_vfx_plugin_sha256 = $battleVfxHash
        vfx_library_root = $paths.VfxLibraryRoot
        phase_cpu_time = $PhaseCpuTime.IsPresent
        view = $View; eager_battle_preparation = $EagerBattlePreparation.IsPresent
        graphics_quality = $(if ($GraphicsQuality) { $GraphicsQuality } else { 'saved' })
        serial_battle_vfx = $SerialBattleVfx.IsPresent; inline_battle_vfx = $InlineBattleVfx.IsPresent
        separate_rain_cover = $SeparateRainCover.IsPresent
        runs = $runs.ToArray()
    } | ConvertTo-Json -Depth 10 | Set-Content -Encoding UTF8 -LiteralPath (Join-Path $output 'report.json')
    Write-Output $output
} finally {
    foreach ($key in $previousTrace.Keys) {
        [Environment]::SetEnvironmentVariable($key, $previousTrace[$key], 'Process')
    }
    Pop-Location
}
