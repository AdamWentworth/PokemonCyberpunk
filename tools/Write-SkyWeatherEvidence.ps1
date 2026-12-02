[CmdletBinding()]
param([Parameter(Mandatory)][string]$OutputRoot,
      [ValidateSet('Debug','RelWithDebInfo','Release')][string]$Configuration='RelWithDebInfo',
      [switch]$LegacyEditor)
$ErrorActionPreference='Stop'
$projectRoot=(Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
. (Join-Path $PSScriptRoot 'CyberpunkContent.ps1')
$paths=Get-CyberpunkContentPaths -ProjectRoot $projectRoot -Configuration $Configuration
$repositories=@{game=$projectRoot;engine=$paths.EngineRoot;models=$paths.ModelSupportRoot;vfx=$paths.VfxLibraryRoot}
if (-not $repositories.models) { $repositories.models=Join-Path $paths.EngineRoot '../PokemonModelSupport' }
$editorHost = if ($LegacyEditor) { 'legacy' } else { 'qt' }
$editor = if ($LegacyEditor) {
    Join-Path $paths.EngineRoot "build-presentation/$Configuration/PhlosionEditor.exe"
} else {
    Join-Path $paths.EngineRoot "build/$Configuration/qt-editor/PhlosionQtEditor.exe"
}
$manifest=[ordered]@{schema='cyberpunk-sky-weather-evidence-v1';captured_utc=[DateTime]::UtcNow.ToString('o');configuration=$Configuration;editor_host=$editorHost;repositories=@{};binaries=@{};shaders=@{}}
foreach ($name in $repositories.Keys) {
    $repo=(Resolve-Path -LiteralPath $repositories[$name]).Path
    $head=& git -C $repo rev-parse HEAD
    if ($LASTEXITCODE -ne 0) { throw "Cannot identify $name revision" }
    $changed=@(& git -C $repo diff --name-only HEAD)
    if ($LASTEXITCODE -ne 0) { throw "Cannot inspect $name diff" }
    $changed+=@(& git -C $repo ls-files --others --exclude-standard)
    if ($LASTEXITCODE -ne 0) { throw "Cannot inspect $name additions" }
    $files=@{}
    foreach ($relative in $changed | Sort-Object -Unique) {
        $file=Join-Path $repo $relative
        $files[$relative]=if (Test-Path -LiteralPath $file -PathType Leaf) { (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant() } else { 'deleted' }
    }
    $manifest.repositories[$name]=@{root=$repo;head=$head;changed=$files}
}
foreach ($file in @("$projectRoot/build/$Configuration/CyberpunkRuntime.exe",
    "$projectRoot/build/$Configuration/CyberpunkBattleVfx.dll",
    "$projectRoot/build/$Configuration/CyberpunkBattleRules.dll",
    "$projectRoot/.phlosion/editor/$Configuration/CyberpunkEditorPlugin.dll",
    "$projectRoot/.phlosion/editor/$Configuration/PokemonModelRuntime.dll",
    "$projectRoot/.phlosion/editor/$Configuration/PokemonModelPreviewPlugin.dll",$editor)) {
    $manifest.binaries[$file]=(Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant()
}
foreach ($file in Get-ChildItem -LiteralPath "$projectRoot/.phlosion/materials/world" -File) {
    $manifest.shaders[$file.Name]=(Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
}
New-Item -ItemType Directory -Force -Path $OutputRoot | Out-Null
$manifest | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath (Join-Path $OutputRoot 'manifest.json') -Encoding UTF8
