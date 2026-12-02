[CmdletBinding()]
param(
    [ValidateSet('RelWithDebInfo','Debug')][string]$Configuration = 'RelWithDebInfo',
    [ValidateSet('vulkan','d3d12')][string[]]$Backends = @(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1")),
    [string[]]$Cases = @(),
    [string]$OutputRoot = '',
    [switch]$SkipReport
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$engine = (Resolve-Path (Join-Path $root '../../Phlosion/PhlosionEngine')).Path
$editor = Join-Path $engine "build/$Configuration/qt-editor/PhlosionQtEditor.exe"
if (!(Test-Path -LiteralPath $editor -PathType Leaf)) {
    throw "Missing Qt editor executable: $editor. Build PhlosionQtEditor in $Configuration."
}
$output = Join-Path $root "artifacts/battle-assets/$Configuration"
if ($OutputRoot) { $output = [IO.Path]::GetFullPath($OutputRoot) }
$matrix = @(
    @{Name='bite-attack'; Id='vfx/bite-attack'; Time=.4},
    @{Name='bite-damage'; Id='vfx/bite-damage'; Time=.55},
    @{Name='confusion-attack'; Id='vfx/confusion-attack'; Time=.83},
    @{Name='confusion-damage'; Id='vfx/confusion-damage'; Time=.5},
    @{Name='moonlight'; Id='vfx/moonlight'; Time=2.0},
    @{Name='morning-sun'; Id='vfx/morning-sun'; Time=2.0},
    @{Name='reflect'; Id='vfx/reflect'; Time=1.0},
    @{Name='helping-hand-attack'; Id='vfx/helping-hand-attack'; Time=.7},
    @{Name='helping-hand-special'; Id='vfx/helping-hand-special'; Time=1.0},
    @{Name='quick-attack'; Id='vfx/quick-attack-damage'; Time=.066},
    @{Name='swift-attack'; Id='vfx/swift-attack'; Time=.8},
    @{Name='swift-damage'; Id='vfx/swift-damage'; Time=.5},
    @{Name='swift-combined'; Id='vfx/swift-combined'; Time=1.7},
    @{Name='umbreon'; Id='colosseum/umbreon'; Time=.7; Clip=0},
    @{Name='espeon'; Id='colosseum/espeon'; Time=.7; Clip=1},
    @{Name='poochyena'; Id='colosseum/poochyena'; Time=.7; Clip=0},
    @{Name='zigzagoon'; Id='colosseum/zigzagoon'; Time=.7; Clip=0},
    @{Name='umbreon-shiny'; Id='colosseum/umbreon-shiny'; Time=.7; Clip=0},
    @{Name='espeon-shiny'; Id='colosseum/espeon-shiny'; Time=.7; Clip=1},
    @{Name='poochyena-shiny'; Id='colosseum/poochyena-shiny'; Time=.7; Clip=0},
    @{Name='zigzagoon-shiny'; Id='colosseum/zigzagoon-shiny'; Time=.7; Clip=0},
    @{Name='wes'; Id='colosseum/wes'; Time=.7; Clip=1},
    @{Name='willie'; Id='colosseum/willie'; Time=.7; Clip=1}
)
$sv = @(Get-ChildItem (Join-Path $root 'content/phlosion/objects') -Directory -Filter '0196_Espeon_SV-*')
if ($sv.Count -ne 1) { throw 'Expected the existing SV Espeon package' }
$matrix += @{Name='espeon-sv'; Id="content/phlosion/objects/$($sv[0].Name)/0196_Espeon_SV.phlo"; Time=.7; Clip=0}
if ($Cases.Count) {
    if (@($Cases | Where-Object { $_ -notin $matrix.Name }).Count) { throw 'Unknown battle asset case' }
    $matrix = @($matrix | Where-Object { $_.Name -in $Cases })
}
$variables = @{
    PHLOSION_VFX_LIBRARY_ROOT = (Resolve-Path (Join-Path $root '../../VFX/VFXLibrary')).Path
    PHLOSION_COLOSSEUM_MODEL_ROOT = 'D:/Projects/Research/Pokemon/Colosseum/BattleCast'
    PHLOSION_EXPLORATION_CASE = 'walk'
    PHLOSION_BACKEND_SCREENSHOT_PATH = ''
    PHLOSION_BACKEND_SCREENSHOT_FRAME = '5'
    PHLOSION_BACKEND_SCREENSHOT_DEFER = '0'
}
$old = @{}
foreach ($name in $variables.Keys) { $old[$name] = [Environment]::GetEnvironmentVariable($name, 'Process') }
try {
    foreach ($name in $variables.Keys) { [Environment]::SetEnvironmentVariable($name, $variables[$name], 'Process') }
    foreach ($case in $matrix) {
        foreach ($api in $Backends) {
            $run = Join-Path $output "$($case.Name)/$api"
            New-Item -ItemType Directory -Path $run -Force | Out-Null
            $png = Join-Path $run 'capture.png'
            $metrics = Join-Path $run 'metrics.json'
            $env:PHLOSION_BACKEND_SCREENSHOT_PATH = $png
            $started = [DateTime]::UtcNow
            $time = $case.Time.ToString([Globalization.CultureInfo]::InvariantCulture)
            $arguments = @("--project=$root/phlosion.project.json", "--renderer=$api",
                '--hidden', '--viewport-size=272x197', '--frames=7', '--fixed-delta=0.016666667',
                "--asset-preview=$($case.Id)", "--asset-preview-time=$time",
                "--state-directory=$run/state", "--metrics-output=$metrics")
            if ($case.ContainsKey('Clip')) { $arguments += "--asset-preview-animation=$($case.Clip)" }
            Push-Location $engine
            try {
                $ErrorActionPreference = 'Continue'
                try {
                    & $editor @arguments *> "$run/editor.log"
                    $nativeExit = $LASTEXITCODE
                } finally { $ErrorActionPreference = 'Stop' }
            } finally { Pop-Location }
            if ($nativeExit -ne 0) { throw "$($case.Name)/$api failed; see $run/editor.log" }
            foreach ($path in @($png,$metrics)) {
                if (-not (Test-Path -LiteralPath $path) -or (Get-Item -LiteralPath $path).LastWriteTimeUtc -lt $started) {
                    throw "Missing/stale asset evidence: $path"
                }
            }
            $observed = Get-Content -LiteralPath $metrics -Raw | ConvertFrom-Json
            if ($observed.capture.host -ne 'qt' -or !$observed.capture.hidden -or
                $observed.capture.viewport_width -ne 272 -or $observed.capture.viewport_height -ne 197 -or
                !$observed.asset_preview.ready -or
                [Math]::Abs($observed.asset_preview.animation_time_seconds - $case.Time) -gt .001 -or
                ($case.ContainsKey('Clip') -and $observed.asset_preview.animation_index -ne $case.Clip)) {
                throw "Unexpected preview pose: $($case.Name)/$api. See $metrics"
            }
            Write-Host "PASS $($case.Name)/$api capture"
        }
    }
    if (-not $SkipReport) {
        $reportArgs = @($output, '--cases') + @($matrix.Name) + @('--apis') + $Backends
        $ErrorActionPreference = 'Continue'
        try {
            & py -3.13 (Join-Path $PSScriptRoot 'verify_battle_assets.py') @reportArgs
            $verifyExit = $LASTEXITCODE
        } finally { $ErrorActionPreference = 'Stop' }
        if ($verifyExit -ne 0) { throw 'Battle asset inspector verification failed' }
    }
} finally {
    foreach ($name in $old.Keys) { [Environment]::SetEnvironmentVariable($name, $old[$name], 'Process') }
}
