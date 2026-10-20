[CmdletBinding()]
param(
    [string]$ResearchRoot = 'D:/Projects/Research/Pokemon/PokemonSwitchAssetResearch',
    [string]$SourceProjectDepot = 'D:/ProjectData/Games/PokemonAutochess/Assets/pokemon-autochess',
    [string]$DepotRoot = 'D:/ProjectData/Games/PokemonCyberpunk/Assets',
    [string]$ModelSupportRoot = 'D:/Projects/Phlosion/PokemonModelSupport',
    [switch]$PlanOnly,
    [switch]$Force,
    [switch]$SkipBuild
)

$ErrorActionPreference = 'Stop'
$gameRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$research = (Resolve-Path -LiteralPath $ResearchRoot).Path
$modelSupport = (Resolve-Path -LiteralPath $ModelSupportRoot).Path
$importer = Join-Path $research 'tools/assets/import_gamefreak_pokemon.ps1'
$recipe = Join-Path $research 'tools/assets/gamefreak_pokemon_imports_cyberpunk.json'
$forge = Join-Path $gameRoot 'build/Debug/PokemonModelCook.exe'
$payloadModule = Join-Path $modelSupport 'tools/NativeModelPayloadStore.psm1'
foreach ($path in @($importer, $recipe)) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing research input: $path" }
}
if (-not $PlanOnly) {
    if (-not $SkipBuild) {
        & cmake --build (Join-Path $gameRoot 'build') --config Debug --target PokemonModelCook
        if ($LASTEXITCODE -ne 0) { throw 'Model cooker build failed' }
    }
    foreach ($path in @($forge, $payloadModule)) {
        if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { throw "Missing authoring tool: $path" }
    }
}
$arguments = @{
    RecipePath = $recipe
    DepotRoot = $DepotRoot
    PublicationProjectName = 'pokemon-cyberpunk'
    SourceProjectDepot = $SourceProjectDepot
    GameRoot = $gameRoot
    ForgePath = $forge
    PayloadStoreModule = $payloadModule
    PlanOnly = $PlanOnly
    Force = $Force
    SkipBuild = $SkipBuild
    Cook = (-not $PlanOnly)
    PublishCookedDependencies = (-not $PlanOnly)
}
& $importer @arguments
if ($LASTEXITCODE -ne 0) { throw "SV Pokemon import failed: $LASTEXITCODE" }
if (-not $PlanOnly) { & (Join-Path $PSScriptRoot 'Verify-Pokemon-Models.ps1') }
