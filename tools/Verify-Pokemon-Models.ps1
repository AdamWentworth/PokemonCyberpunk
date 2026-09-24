[CmdletBinding()]
param([string]$GameRoot = '')

$ErrorActionPreference = 'Stop'
if (-not $GameRoot) { $GameRoot = Join-Path $PSScriptRoot '..' }
$root = (Resolve-Path -LiteralPath $GameRoot).Path
$package = Get-Content -LiteralPath (Join-Path $root 'config/assets/pokemon_model_package.json') -Raw | ConvertFrom-Json
$expectedSpecies = @{ 196='Espeon'; 197='Umbreon'; 261='Poochyena'; 262='Mightyena' }
if ($package.schema -ne 'pokemon-cyberpunk-model-package-v1' -or
    @($package.models).Count -ne $expectedSpecies.Count) {
    throw 'Unexpected Pokemon model package schema or species count'
}

function Assert-FileHash([string]$Path, [string]$Expected) {
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { throw "Missing model package file: $Path" }
    $actual = (Get-FileHash -LiteralPath $Path -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($actual -ne $Expected) { throw "Model package hash mismatch: $Path" }
}

$seen = [System.Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
$seenSpecies = [System.Collections.Generic.HashSet[int]]::new()
foreach ($model in $package.models) {
    $speciesId = [int]$model.species_id
    if (-not $expectedSpecies.ContainsKey($speciesId) -or
        [string]$model.species_name -ne $expectedSpecies[$speciesId] -or
        -not $seenSpecies.Add($speciesId) -or
        @($model.variants).Count -ne 2 -or
        @($model.variants.appearance | Sort-Object) -join ',' -ne 'regular,shiny') {
        throw "Unexpected variants for $($model.species_name)"
    }
    foreach ($variant in $model.variants) {
        $stem = [string]$variant.stem
        if (-not $seen.Add($stem) -or $stem -notmatch ('^{0:D4}_{1}_SV(_Shiny)?$' -f
                [int]$model.species_id, [string]$model.species_name)) {
            throw "Unexpected model identity: $stem"
        }
        $expectedObjectPrefix = "content/phlosion/objects/$stem-"
        $objectRelative = [string]$variant.object
        if (-not $objectRelative.StartsWith($expectedObjectPrefix, [StringComparison]::Ordinal) -or
            -not $objectRelative.EndsWith("/$stem.phlo", [StringComparison]::Ordinal)) {
            throw "Unexpected cooked object identity: $objectRelative"
        }
        $modelPath = Join-Path $root "assets/models/$stem.phmodel"
        $animsetPath = Join-Path $root "assets/models/$stem.animset.json"
        $objectPath = Join-Path $root $objectRelative
        Assert-FileHash $modelPath ([string]$variant.model_sha256)
        Assert-FileHash $animsetPath ([string]$variant.animset_sha256)
        Assert-FileHash $objectPath ([string]$variant.object_sha256)

        $native = Get-Content -LiteralPath $modelPath -Raw | ConvertFrom-Json
        $animset = Get-Content -LiteralPath $animsetPath -Raw | ConvertFrom-Json
        if ($native.schema -ne 'phlosion-native-model-ir-v1' -or
            $native.source.material_variant -ne $variant.appearance -or
            [int]$native.model.vertex_count -le 0 -or
            @($native.skeleton.bones).Count -le 0 -or
            @($native.animations).Count -ne [int]$animset.clip_count) {
            throw "Invalid native model or animation set: $stem"
        }
        $payload = Join-Path (Join-Path $root 'assets/models') ([string]$native.payload.file)
        Assert-FileHash $payload ([string]$native.payload.sha256)
        $sourceTextures = Join-Path $root "assets/models/${stem}_textures"
        if (-not (Test-Path -LiteralPath $sourceTextures -PathType Container)) {
            throw "Missing imported textures for $stem"
        }
        if ($variant.appearance -eq 'shiny' -and
            ([string]::IsNullOrWhiteSpace([string]$native.source.material_source_sha256) -or
                -not @(Get-ChildItem -LiteralPath $sourceTextures -File -Filter '*rare_alb*').Count)) {
            throw "Shiny material provenance or palette missing for $stem"
        }
        $objectDirectory = Split-Path -Parent $objectPath
        foreach ($dependency in @('model.phmesh', 'model.phskel', 'model.phanim', 'model.phmat')) {
            if (-not (Test-Path -LiteralPath (Join-Path $objectDirectory $dependency) -PathType Leaf)) {
                throw "Missing cooked dependency for $stem`: $dependency"
            }
        }
        $sharedTextures = Join-Path $root 'content/phlosion/dependencies/ktx2'
        if (-not (Test-Path -LiteralPath $sharedTextures -PathType Container) -or
            -not @(Get-ChildItem -LiteralPath $sharedTextures -File -Filter '*.ktx2').Count) {
            throw 'Missing cooked shared textures'
        }
        Write-Host "PASS $stem`: $($native.model.vertex_count) vertices, $($animset.clip_count) clips"
    }
}
