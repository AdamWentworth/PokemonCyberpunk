[CmdletBinding()]
param(
    [Parameter(Mandatory=$true)][string]$ProjectRoot,
    [Parameter(Mandatory=$true)][string]$EngineRoot,
    [Parameter(Mandatory=$true)][string]$Configuration
)
$ErrorActionPreference = 'Stop'
$receiptPath = Join-Path $ProjectRoot ".phlosion/editor-build-$Configuration.json"
if (!(Test-Path -LiteralPath $receiptPath)) { return $false }
$receipt = Get-Content -LiteralPath $receiptPath -Raw | ConvertFrom-Json
function Fail-Build([string]$Reason) {
    throw "The published editor build is stale or incomplete: $Reason. Publish a matching build from build worker before launching."
}
if ($receipt.schema -ne 'cyberpunk-editor-build-v1' -or $receipt.configuration -ne $Configuration) {
    Fail-Build 'invalid receipt'
}
$projectsRoot = [IO.Path]::GetFullPath((Join-Path $ProjectRoot '../..'))
$repositories = @{ game=$ProjectRoot; engine=$EngineRoot }
$lock = Get-Content (Join-Path $ProjectRoot 'dependencies.lock.json') -Raw | ConvertFrom-Json
foreach ($dependency in $lock.dependencies) {
    $path = [IO.Path]::GetFullPath((Join-Path $projectsRoot $dependency.path))
    $repositories[$dependency.name] = $path
}
foreach ($name in $repositories.Keys) {
    $path = $repositories[$name]
    $head = & git -C $path rev-parse HEAD
    if ($LASTEXITCODE -ne 0 -or $head -ne $receipt.revisions.$name) { Fail-Build "revision mismatch in $name" }
    $dirty = & git -C $path status --porcelain=v1 --untracked-files=normal
    if ($LASTEXITCODE -ne 0 -or $dirty) { Fail-Build "unpublished source changes in $name" }
}
$required = @(
    "engine/build-presentation/$Configuration/PhlosionEditor.exe",
    "engine/build-presentation/generated/vulkan/debug.vert.spv",
    "game/build/$Configuration/CyberpunkRuntime.exe",
    "game/build/$Configuration/CyberpunkEditorPlugin.dll",
    "game/build/$Configuration/CyberpunkBattleVfx.dll",
    "game/build/$Configuration/CyberpunkBattleRules.dll",
    "game/build/$Configuration/PokemonModelRuntime.dll",
    "game/build/$Configuration/PokemonModelPreviewPlugin.dll",
    'game/config/render/world_materials.json'
)
$seen = @{}
foreach ($file in $receipt.files) {
    if ($file.root -notin @('engine','game') -or [IO.Path]::IsPathRooted($file.path) -or
        $file.sha256 -notmatch '^[a-f0-9]{64}$') { Fail-Build 'invalid file entry' }
    $root = [IO.Path]::GetFullPath($repositories[$file.root]).TrimEnd('\','/')
    $path = [IO.Path]::GetFullPath((Join-Path $root $file.path))
    if (!$path.StartsWith($root + [IO.Path]::DirectorySeparatorChar,[StringComparison]::OrdinalIgnoreCase)) {
        Fail-Build 'file escapes its repository'
    }
    $key = "$($file.root)/$($file.path)"
    if ($seen.ContainsKey($key)) { Fail-Build "duplicate $key" }
    $seen[$key] = $true
    if (!(Test-Path -LiteralPath $path -PathType Leaf) -or
        (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant() -ne $file.sha256) {
        Fail-Build "missing or modified $key"
    }
}
foreach ($key in $required) { if (!$seen.ContainsKey($key)) { Fail-Build "missing receipt entry $key" } }
Write-Host "Using verified $Configuration editor build from $($receipt.built_on)."
return $true
