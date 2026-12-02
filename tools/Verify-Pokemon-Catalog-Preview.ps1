[CmdletBinding()]
param(
    [ValidateSet('Debug','RelWithDebInfo')][string]$Configuration = 'RelWithDebInfo',
    [string]$OutputDirectory = 'artifacts/pokemon-catalog-preview',
    [string[]]$Backends = @(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1")),
    [string[]]$Cases = @(),
    [switch]$LegacyEditor
)

$ErrorActionPreference = 'Stop'
$policyReference = @(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1"))[0]
$projectRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$engineRoot = (Resolve-Path -LiteralPath (Join-Path $projectRoot '../../Phlosion/PhlosionEngine')).Path
$catalogRoot = if ($env:PHLOSION_POKEMON_CATALOG_ROOT) { $env:PHLOSION_POKEMON_CATALOG_ROOT } else { 'D:/ProjectData/Phlosion/PokemonModels/cooked' }
$editor = if ($LegacyEditor) {
    Join-Path $engineRoot "build-presentation/$Configuration/PhlosionEditor.exe"
} else {
    Join-Path $engineRoot "build/$Configuration/qt-editor/PhlosionQtEditor.exe"
}
$project = Join-Path $projectRoot 'phlosion.project.json'
$output = [IO.Path]::GetFullPath([IO.Path]::Combine($projectRoot, $OutputDirectory))
$layout = Join-Path $projectRoot 'config/editor/material_capture_layout.ini'
$materialProfile = Join-Path $projectRoot 'config/render/world_materials.json'
$limits = (Get-Content (Join-Path $projectRoot 'config/render/model_preview_thresholds.json') -Raw |
    ConvertFrom-Json)
Import-Module (Join-Path $engineRoot 'tools/render/RenderParityImageDiff.psm1') -Force
Import-Module (Join-Path $engineRoot 'tools/render/RenderParityContentGuard.psm1') -Force

& (Join-Path $PSScriptRoot 'Attach-Pokemon-Catalog.ps1') -CatalogRoot $catalogRoot | Out-Host
$inputs = @($editor, $project, $materialProfile,
    (Join-Path $projectRoot ".phlosion/editor/$Configuration/PokemonModelPreviewPlugin.dll"))
if ($LegacyEditor) { $inputs += $layout }
foreach ($path in $inputs) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) {
        throw "Missing preview input: $path. Run tools/Launch-Editor.ps1 first."
    }
}
$profile = Get-Content -LiteralPath $materialProfile -Raw | ConvertFrom-Json
if ($profile.id -ne 'pokemon.character-surfaces' -or $profile.version -lt 3 -or !$profile.transparent_families) {
    throw 'Build the composed Cyberpunk material profile with tools/Launch-Editor.ps1 before verifying.'
}

$matrix = @(
    @{ Name='espeon'; Mount='content/phlosion'; Stem='0196_Espeon_SV'; Vertices=9002; Bones=70 },
    @{ Name='espeon-shiny'; Mount='content/phlosion'; Stem='0196_Espeon_SV_Shiny'; Vertices=9002; Bones=70 },
    @{ Name='espeon-shiny-gc-original'; Mount='content/phlosion'; Stem='0196_Espeon_SV_Shiny_Colosseum'; Vertices=9002; Bones=70 },
    @{ Name='espeon-shiny-gc-idle'; Mount='content/phlosion'; Stem='0196_Espeon_SV_Shiny_Colosseum'; Vertices=9002; Bones=70; Animation=77; Time=.7 },
    @{ Name='espeon-shiny-gc-gem-idle-peak'; Mount='content/phlosion'; Stem='0196_Espeon_SV_Shiny_Colosseum'; Vertices=9002; Bones=70; Animation=77; Time=.9 },
    @{ Name='espeon-shiny-gc-gem-attack-peak'; Mount='content/phlosion'; Stem='0196_Espeon_SV_Shiny_Colosseum'; Vertices=9002; Bones=70; Animation=78; Time=2.566666667 },
    @{ Name='espeon-shiny-gc-attack-plant'; Mount='content/phlosion'; Stem='0196_Espeon_SV_Shiny_Colosseum'; Vertices=9002; Bones=70; Animation=78; Time=3.4 },
    @{ Name='espeon-shiny-gc-damage-knee'; Mount='content/phlosion'; Stem='0196_Espeon_SV_Shiny_Colosseum'; Vertices=9002; Bones=70; Animation=79; Time=.216666667 },
    @{ Name='espeon-shiny-gc-faint'; Mount='content/phlosion'; Stem='0196_Espeon_SV_Shiny_Colosseum'; Vertices=9002; Bones=70; Animation=80; Time=3.9 },
    @{ Name='espeon-gc-idle'; Mount='content/phlosion'; Stem='0196_Espeon_SV_Colosseum'; Vertices=9002; Bones=70; Animation=77; Time=.7 },
    @{ Name='espeon-gc-idle-subframe'; Mount='content/phlosion'; Stem='0196_Espeon_SV_Colosseum'; Vertices=9002; Bones=70; Animation=77; Time=.704166667 },
    @{ Name='espeon-gc-gem-idle-peak'; Mount='content/phlosion'; Stem='0196_Espeon_SV_Colosseum'; Vertices=9002; Bones=70; Animation=77; Time=.9 },
    @{ Name='espeon-gc-gem-attack-peak'; Mount='content/phlosion'; Stem='0196_Espeon_SV_Colosseum'; Vertices=9002; Bones=70; Animation=78; Time=2.566666667 },
    @{ Name='espeon-gc-attack'; Mount='content/phlosion'; Stem='0196_Espeon_SV_Colosseum'; Vertices=9002; Bones=70; Animation=78; Time=2.8 },
    @{ Name='espeon-gc-attack-plant'; Mount='content/phlosion'; Stem='0196_Espeon_SV_Colosseum'; Vertices=9002; Bones=70; Animation=78; Time=3.4 },
    @{ Name='espeon-gc-attack-plant-subframe'; Mount='content/phlosion'; Stem='0196_Espeon_SV_Colosseum'; Vertices=9002; Bones=70; Animation=78; Time=3.404166667 },
    @{ Name='espeon-gc-damage'; Mount='content/phlosion'; Stem='0196_Espeon_SV_Colosseum'; Vertices=9002; Bones=70; Animation=79; Time=.5 },
    @{ Name='espeon-gc-damage-knee'; Mount='content/phlosion'; Stem='0196_Espeon_SV_Colosseum'; Vertices=9002; Bones=70; Animation=79; Time=.216666667 },
    @{ Name='espeon-gc-damage-recovery'; Mount='content/phlosion'; Stem='0196_Espeon_SV_Colosseum'; Vertices=9002; Bones=70; Animation=79; Time=2.370833333 },
    @{ Name='espeon-gc-faint'; Mount='content/phlosion'; Stem='0196_Espeon_SV_Colosseum'; Vertices=9002; Bones=70; Animation=80; Time=3.9 },
    @{ Name='umbreon'; Mount='content/phlosion'; Stem='0197_Umbreon_SV'; Vertices=5472; Bones=55 },
    @{ Name='umbreon-shiny'; Mount='content/phlosion'; Stem='0197_Umbreon_SV_Shiny'; Vertices=5472; Bones=55 },
    @{ Name='umbreon-gc-idle'; Mount='content/phlosion'; Stem='0197_Umbreon_SV_Colosseum'; Vertices=5472; Bones=55; Animation=77; Time=.7 },
    @{ Name='umbreon-gc-idle-subframe'; Mount='content/phlosion'; Stem='0197_Umbreon_SV_Colosseum'; Vertices=5472; Bones=55; Animation=77; Time=.704166667 },
    @{ Name='umbreon-gc-idle-bent'; Mount='content/phlosion'; Stem='0197_Umbreon_SV_Colosseum'; Vertices=5472; Bones=55; Animation=77; Time=.4 },
    @{ Name='umbreon-gc-idle-extended'; Mount='content/phlosion'; Stem='0197_Umbreon_SV_Colosseum'; Vertices=5472; Bones=55; Animation=77; Time=1.4 },
    @{ Name='umbreon-gc-physical'; Mount='content/phlosion'; Stem='0197_Umbreon_SV_Colosseum'; Vertices=5472; Bones=55; Animation=78; Time=.7 },
    @{ Name='umbreon-gc-physical-subframe'; Mount='content/phlosion'; Stem='0197_Umbreon_SV_Colosseum'; Vertices=5472; Bones=55; Animation=78; Time=.704166667 },
    @{ Name='umbreon-gc-damage'; Mount='content/phlosion'; Stem='0197_Umbreon_SV_Colosseum'; Vertices=5472; Bones=55; Animation=79; Time=.166666667 },
    @{ Name='umbreon-gc-faint'; Mount='content/phlosion'; Stem='0197_Umbreon_SV_Colosseum'; Vertices=5472; Bones=55; Animation=80; Time=4.5 },
    @{ Name='umbreon-gc-special-a'; Mount='content/phlosion'; Stem='0197_Umbreon_SV_Colosseum'; Vertices=5472; Bones=55; Animation=81; Time=1.666666667 },
    @{ Name='umbreon-gc-special-b'; Mount='content/phlosion'; Stem='0197_Umbreon_SV_Colosseum'; Vertices=5472; Bones=55; Animation=82; Time=.5 },
    @{ Name='umbreon-gc-rings-dim'; Mount='content/phlosion'; Stem='0197_Umbreon_SV_Colosseum'; Vertices=5472; Bones=55; Animation=77; Time=0 },
    @{ Name='umbreon-gc-rings-color'; Mount='content/phlosion'; Stem='0197_Umbreon_SV_Colosseum'; Vertices=5472; Bones=55; Animation=77; Time=.85 },
    @{ Name='umbreon-gc-rings-peak'; Mount='content/phlosion'; Stem='0197_Umbreon_SV_Colosseum'; Vertices=5472; Bones=55; Animation=77; Time=.95 },
    @{ Name='umbreon-shiny-gc-rings-dim'; Mount='content/phlosion'; Stem='0197_Umbreon_SV_Shiny_Colosseum'; Vertices=5472; Bones=55; Animation=77; Time=0 },
    @{ Name='umbreon-shiny-gc-rings-color'; Mount='content/phlosion'; Stem='0197_Umbreon_SV_Shiny_Colosseum'; Vertices=5472; Bones=55; Animation=77; Time=.85 },
    @{ Name='umbreon-shiny-gc-rings-peak'; Mount='content/phlosion'; Stem='0197_Umbreon_SV_Shiny_Colosseum'; Vertices=5472; Bones=55; Animation=77; Time=.95 },
    @{ Name='umbreon-gc-original'; Mount='content/phlosion'; Stem='0197_Umbreon_SV_Colosseum'; Vertices=5472; Bones=55 },
    @{ Name='umbreon-shiny-gc-original'; Mount='content/phlosion'; Stem='0197_Umbreon_SV_Shiny_Colosseum'; Vertices=5472; Bones=55 },
    @{ Name='poochyena'; Mount='content/phlosion'; Stem='0261_Poochyena_SV'; Vertices=5258; Bones=72 },
    @{ Name='poochyena-shiny'; Mount='content/phlosion'; Stem='0261_Poochyena_SV_Shiny'; Vertices=5258; Bones=72 },
    @{ Name='mightyena'; Mount='content/phlosion'; Stem='0262_Mightyena_SV'; Vertices=8548; Bones=101 },
    @{ Name='mightyena-shiny'; Mount='content/phlosion'; Stem='0262_Mightyena_SV_Shiny'; Vertices=8548; Bones=101 },
    @{ Name='bulbasaur-sv'; Mount='content/autochess'; Stem='0001_Bulbasaur_SV'; Vertices=0; Bones=0 },
    @{ Name='bulbasaur-za'; Mount='content/autochess'; Stem='0001_Bulbasaur_ZA'; Vertices=0; Bones=0 },
    @{ Name='bulbasaur-za-source'; Mount='content/autochess'; Stem='0001_Bulbasaur_ZA'; Vertices=0; Bones=0; Lighting='za' }
)
if ($Cases.Count) {
    $unknown = @($Cases | Where-Object { $_ -notin $matrix.Name })
    if ($unknown.Count) { throw "Unknown preview cases: $($unknown -join ', ')" }
    $matrix = @($matrix | Where-Object { $_.Name -in $Cases })
}
if (-not $matrix.Count -or @($Backends | Where-Object { $_ -notin @(& (Join-Path $PSScriptRoot "Get-ProjectRenderers.ps1")) }).Count) {
    throw 'Choose valid preview cases and renderer APIs.'
}

$previous = @{}
foreach ($name in @('PHLOSION_BACKEND_SCREENSHOT_PATH', 'PHLOSION_BACKEND_SCREENSHOT_FRAME', 'PHLOSION_MODEL_PROBE_ROOT')) {
    $previous[$name] = [Environment]::GetEnvironmentVariable($name, 'Process')
}
$env:PHLOSION_MODEL_PROBE_ROOT = Join-Path $catalogRoot 'probes'
$results = @()
$caseImages = @{}
try {
    foreach ($case in $matrix) {
        $animation = if ($case.ContainsKey('Animation')) { $case.Animation } else { 0 }
        $time = if ($case.ContainsKey('Time')) { $case.Time } else { .7 }
        $objectRoot = Join-Path $projectRoot "$($case.Mount)/objects"
        $matches = @(Get-ChildItem -LiteralPath $objectRoot -Directory -Filter "$($case.Stem)-*" |
            Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName "$($case.Stem).phlo") -PathType Leaf })
        if ($matches.Count -ne 1) {
            throw "Expected one cooked package for $($case.Stem), found $($matches.Count)."
        }
        $relativeObject = "$($case.Mount)/objects/$($matches[0].Name)/$($case.Stem).phlo"
        $images = @{}
        foreach ($backend in $Backends) {
            $run = Join-Path $output "$($case.Name)/$backend"
            $state = Join-Path $run 'state'
            New-Item -ItemType Directory -Path $state -Force | Out-Null
            if ($LegacyEditor) { Copy-Item -LiteralPath $layout -Destination (Join-Path $state 'layout.ini') -Force }
            $image = Join-Path $run 'capture.png'
            $metricsPath = Join-Path $run 'metrics.json'
            foreach ($old in @($image, $metricsPath)) {
                if (Test-Path -LiteralPath $old) { Remove-Item -LiteralPath $old }
            }
            $env:PHLOSION_BACKEND_SCREENSHOT_PATH = $image
            $env:PHLOSION_BACKEND_SCREENSHOT_FRAME = '5'
            $arguments = @("--project=$project", "--renderer=$backend", '--hidden',
                '--frames=7', '--fixed-delta=0.0001',
                "--state-directory=$state", "--metrics-output=$metricsPath",
                "--asset-preview=$relativeObject", "--asset-preview-animation=$animation",
                "--asset-preview-time=$time", '--asset-preview-quality=ultra',
                '--asset-preview-material-view=composite')
            if ($LegacyEditor) {
                $arguments += '--no-auto-reload'
            } else {
                # Match the authored three-quarter composition used by the pixel guards.
                $arguments += @('--viewport-size=890x390', '--asset-preview-yaw=26.99584',
                    '--asset-preview-elevation=12.32853', '--asset-preview-zoom=1.34042', '--asset-preview-fov=36')
            }
            if ($case.Lighting) { $arguments += "--asset-preview-lighting=$($case.Lighting)" }
            Push-Location $engineRoot
            try {
                $ErrorActionPreference = 'Continue'
                try {
                    & $editor @arguments *> (Join-Path $run 'editor.log')
                    $exitCode = $LASTEXITCODE
                } finally { $ErrorActionPreference = 'Stop' }
            } finally { Pop-Location }
            if ($exitCode -ne 0 -or -not (Test-Path $image) -or
                -not (Test-Path $metricsPath)) {
                throw "Preview capture failed: $($case.Name)/$backend. See $run/editor.log"
            }
            $metrics = Get-Content $metricsPath -Raw | ConvertFrom-Json
            $preview = $metrics.asset_preview
            if ($case.Name -eq 'umbreon-gc-faint' -and
                ($preview.animation_time_seconds -lt 4.5 -or
                 $preview.animation_time_seconds -ge $preview.animation_duration_seconds)) {
                throw 'Faint capture wrapped past its terminal pose'
            }
            $assets = @($metrics.project.editor_contents.assets | Where-Object { $_.type -eq 'Character Prefab' })
            if ($metrics.renderer.backend -ne $backend -or (!$LegacyEditor -and $metrics.capture.host -ne 'qt') -or -not $preview.ready -or
                $preview.path -ne $relativeObject -or $preview.vertex_count -le 0 -or
                $preview.triangle_count -le 0 -or $preview.bone_count -le 0 -or
                $preview.texture_count -le 0 -or $preview.animation_index -ne $animation -or
                [Math]::Abs($preview.animation_time_seconds - $time) -gt .001 -or
                ($case.Lighting -eq 'za' -and $preview.lighting_profile -ne 4) -or
                $metrics.renderer.last_frame_stats.triangles -le 0 -or
                $assets.Count -ne 582 -or
                @($assets | Where-Object { $_.type -ne 'Character Prefab' }).Count -ne 0 -or
                @($assets | Where-Object { -not $_.previewable }).Count -ne 0 -or
                @($assets | Where-Object { $_.id -like 'content/autochess/*' }).Count -ne 570 -or
                @($assets | Where-Object { $_.id -like 'content/phlosion/*' }).Count -ne 12 -or
                ($case.Vertices -and $preview.vertex_count -ne $case.Vertices) -or
                ($case.Bones -and $preview.bone_count -ne $case.Bones)) {
                throw "Preview or catalog contract mismatch: $($case.Name)/$backend"
            }
            $bitmap = [Drawing.Bitmap]::new($image)
            $modelImage = Join-Path $run 'model.png'
            try {
                $width = if ($LegacyEditor) { 1440 } else { 890 }
                $height = if ($LegacyEditor) { 900 } else { 390 }
                if ($bitmap.Width -ne $width -or $bitmap.Height -ne $height) {
                    throw "Unexpected preview capture size: $($case.Name)/$backend"
                }
                if ($LegacyEditor) {
                    $crop = $bitmap.Clone([Drawing.Rectangle]::new(542, 121, 890, 390), $bitmap.PixelFormat)
                    try { $crop.Save($modelImage, [Drawing.Imaging.ImageFormat]::Png) } finally { $crop.Dispose() }
                } else {
                    Copy-Item -LiteralPath $image -Destination $modelImage -Force
                }
            } finally { $bitmap.Dispose() }
            $guard = [pscustomobject]@{
                name='visible-model-surface'; x=.42; y=.3; width=.16; height=.4
                maximumNearBlackPixelRatio=1; minimumMidtonePixelRatio=0
                minimumLuminanceStandardDeviation=15
            }
            if ($case.Name -eq 'umbreon-gc-faint') {
                # The collapsed face is below/right of the standing-body region.
                $guard.x = .58; $guard.y = .71
                $guard.width = .18; $guard.height = .21
            }
            if ($case.Name -eq 'umbreon-gc-special-a') {
                # Rings are fully dim at this pose. Check the visible face/eyes,
                # retaining the same contrast threshold rather than requiring yellow.
                $guard.x = .35; $guard.y = .47
                $guard.width = .15; $guard.height = .23
            }
            if (!$LegacyEditor -and $case.Name -eq 'umbreon-gc-damage') {
                # The recoil pose lowers the face and moves it to the right of center.
                $guard.x = .455; $guard.y = .425
                $guard.width = .105; $guard.height = .25
            }
            $content = Test-RenderParityImageContent -ImagePath $modelImage -Guard $guard
            if (-not $content.Passed) {
                throw "No visible model surface: $($case.Name)/$backend ($($content.FailureReasons -join '; '))"
            }
            if ($case.Name -eq 'bulbasaur-sv') {
                $modelBitmap = [Drawing.Bitmap]::new($modelImage)
                try {
                    $surfacePixels = 0
                    $greenPixels = 0
                    for ($y = 170; $y -lt 390; $y += 2) {
                        for ($x = 330; $x -lt 550; $x += 2) {
                            $pixel = $modelBitmap.GetPixel($x, $y)
                            if ($pixel.R -gt 55 -and $pixel.G -gt 55 -and $pixel.B -gt 55) {
                                $surfacePixels++
                                if ($pixel.G -gt $pixel.R + 15 -and
                                    $pixel.G -gt $pixel.B + 2) { $greenPixels++ }
                            }
                        }
                    }
                    if ($surfacePixels -eq 0 -or $greenPixels / $surfacePixels -lt 0.3) {
                        throw "Bulbasaur Composite material palette is missing: $backend"
                    }
                } finally { $modelBitmap.Dispose() }
            }
            $gemCase = $case.Name -replace '^espeon-shiny-', 'espeon-'
            if ($gemCase -in @('espeon-gc-idle','espeon-gc-gem-idle-peak','espeon-gc-gem-attack-peak')) {
                $bitmap = [Drawing.Bitmap]::new($modelImage)
                try {
                    $attackPeak = $gemCase -eq 'espeon-gc-gem-attack-peak'
                    $x0 = if ($attackPeak) { 399 } else { 435 }
                    $y0 = if ($attackPeak) { 228 } else { 145 }
                    $white = 0; $red = 0
                    for ($y=$y0; $y -lt $y0+25; $y++) {
                        for ($x=$x0; $x -lt $x0+21; $x++) {
                            $pixel = $bitmap.GetPixel($x,$y)
                            if ($pixel.R -gt 220 -and $pixel.G -gt 220 -and $pixel.B -gt 220) { $white++ }
                            if ($pixel.R -gt 80 -and $pixel.R -gt $pixel.G+30 -and $pixel.R -gt $pixel.B+10) { $red++ }
                        }
                    }
                    if ($gemCase -eq 'espeon-gc-idle') {
                        if ($red -lt 15 -or $white -gt 3) { throw "Gem did not return to its red surface: $backend" }
                    } elseif ($white -lt 8 -or $red -lt 8) {
                        throw "Missing glint over a red gem: $($case.Name)/$backend (white=$white, red=$red)"
                    }
                } finally { $bitmap.Dispose() }
            }
            if ($case.Name -eq 'espeon') {
                $modelBitmap = [Drawing.Bitmap]::new($modelImage)
                try {
                    $surfacePixels = 0
                    $pinkPixels = 0
                    for ($y = 59; $y -lt 319; $y += 2) {
                        for ($x = 338; $x -lt 558; $x += 2) {
                            $pixel = $modelBitmap.GetPixel($x, $y)
                            if ($pixel.R -gt 60 -and $pixel.G -gt 60 -and $pixel.B -gt 60) {
                                $surfacePixels++
                                if ($pixel.R -gt $pixel.G + 10 -and
                                    $pixel.B -gt $pixel.G + 3) { $pinkPixels++ }
                            }
                        }
                    }
                    if ($surfacePixels -eq 0 -or $pinkPixels / $surfacePixels -lt 0.25) {
                        throw "Espeon Composite material palette is missing: $backend"
                    }
                } finally { $modelBitmap.Dispose() }
            }
            if ($case.Name -in @('espeon', 'espeon-shiny')) {
                $modelBitmap = [Drawing.Bitmap]::new($modelImage)
                try {
                    $pupilPixels = 0
                    $purpleEyePixels = 0
                    # This crop and animation frame place the near eye here.
                    for ($y = 171; $y -le 194; $y++) {
                        for ($x = 407; $x -le 436; $x++) {
                            $pixel = $modelBitmap.GetPixel($x, $y)
                            $highest = [Math]::Max($pixel.R, [Math]::Max($pixel.G, $pixel.B))
                            $lowest = [Math]::Min($pixel.R, [Math]::Min($pixel.G, $pixel.B))
                            if ($pixel.R -ge 180 -and $pixel.G -ge 180 -and
                                $pixel.B -ge 180 -and $highest - $lowest -le 12) {
                                $pupilPixels++
                            }
                            if ($pixel.B -ge $pixel.R + 10 -and
                                $pixel.R -lt 180 -and $pixel.B -ge 80) {
                                $purpleEyePixels++
                            }
                        }
                    }
                    if ($pupilPixels -lt 35 -or $purpleEyePixels -lt 80) {
                        throw "Espeon pupil or purple eye surface is missing: $($case.Name)/$backend (pupil=$pupilPixels, eye=$purpleEyePixels)"
                    }
                } finally { $modelBitmap.Dispose() }
            }
            if ($case.Name -in @('poochyena', 'poochyena-shiny',
                    'mightyena', 'mightyena-shiny')) {
                $modelBitmap = [Drawing.Bitmap]::new($modelImage)
                try {
                    $goldPixels = 0
                    $grayPixels = 0
                    for ($y = 80; $y -le 325; $y += 2) {
                        for ($x = 330; $x -le 560; $x += 2) {
                            $pixel = $modelBitmap.GetPixel($x, $y)
                            if ($pixel.R -gt 95 -and $pixel.G -gt 65 -and
                                $pixel.B -gt 25 -and $pixel.R -ge $pixel.G + 12 -and
                                $pixel.G -ge $pixel.B + 12) { $goldPixels++ }
                            if ($pixel.R -gt 75 -and $pixel.G -gt 75 -and
                                $pixel.B -gt 75 -and
                                [Math]::Abs($pixel.R - $pixel.G) -lt 13 -and
                                [Math]::Abs($pixel.G - $pixel.B) -lt 13) {
                                $grayPixels++
                            }
                        }
                    }
                    $shiny = $case.Name.EndsWith('-shiny')
                    if (($shiny -and ($goldPixels -lt 1000 -or $grayPixels -gt 1000)) -or
                        (-not $shiny -and ($grayPixels -lt 1000 -or $goldPixels -gt 200))) {
                        throw "Hoenn SV coat palette mismatch: $($case.Name)/$backend (gold=$goldPixels, gray=$grayPixels)"
                    }
                } finally { $modelBitmap.Dispose() }
            }
            $images[$backend] = $modelImage
            $results += [pscustomobject]@{
                case=$case.Name; backend=$backend; path=$relativeObject
                vertices=$preview.vertex_count; bones=$preview.bone_count
                triangles=$preview.triangle_count; image=$modelImage
                luminanceVariation=$content.LuminanceStandardDeviation
            }
            Write-Host "PASS $($case.Name)/${backend}: $($preview.vertex_count) vertices, $($preview.bone_count) bones"
        }
        if ($images.ContainsKey($policyReference)) {
            foreach ($backend in @($Backends | Where-Object { $_ -ne $policyReference })) {
                $difference = Compare-RenderParityImages -ReferencePath $images[$policyReference] `
                    -CandidatePath $images[$backend] `
                    -PixelChannelTolerance $limits.pixelChannelTolerance
                if ($difference.MeanAbsoluteError -gt $limits.meanAbsoluteError -or
                    $difference.RootMeanSquareError -gt $limits.rootMeanSquareError -or
                    $difference.ChangedPixelRatio -gt $limits.changedPixelRatio) {
                    throw "Model visual parity failed: $($case.Name)/$backend ($($difference.MeanAbsoluteError) MAE)"
                }
                Write-Host "PASS parity $($case.Name): $policyReference/$backend MAE=$($difference.MeanAbsoluteError)"
            }
        }
        $caseImages[$case.Name] = $images
    }
    foreach ($baseCase in @('umbreon-gc-physical', 'umbreon-gc-idle', 'espeon-gc-idle','espeon-gc-attack-plant')) {
        $subframeCase = "$baseCase-subframe"
        if (-not $caseImages.ContainsKey($baseCase) -or
            -not $caseImages.ContainsKey($subframeCase)) { continue }
        foreach ($backend in $Backends) {
            $difference = Compare-RenderParityImages `
                -ReferencePath $caseImages[$baseCase][$backend] `
                -CandidatePath $caseImages[$subframeCase][$backend] `
                -PixelChannelTolerance $limits.pixelChannelTolerance
            if ($difference.MeanAbsoluteError -le 0.000001) {
                throw "Retarget animation did not interpolate a 1/240-second step: $backend"
            }
            Write-Host "PASS retarget $baseCase subframe interpolation: $backend"
        }
    }
    foreach ($species in @('espeon', 'umbreon', 'poochyena', 'mightyena')) {
        if (-not $caseImages.ContainsKey($species) -or
            -not $caseImages.ContainsKey("$species-shiny")) { continue }
        foreach ($backend in $Backends) {
            $regular = $caseImages[$species][$backend]
            $shiny = $caseImages["$species-shiny"][$backend]
            $difference = Compare-RenderParityImages -ReferencePath $regular `
                -CandidatePath $shiny -PixelChannelTolerance $limits.pixelChannelTolerance
            if ($difference.MeanAbsoluteError -lt 0.001) {
                throw "Regular and shiny previews are not visibly distinct: $species/$backend"
            }
            Write-Host "PASS palette $species/${backend}: MAE=$($difference.MeanAbsoluteError)"
        }
    }
    $results | ConvertTo-Json -Depth 8 | Set-Content (Join-Path $output 'report.json')
} finally {
    foreach ($name in $previous.Keys) {
        [Environment]::SetEnvironmentVariable($name, $previous[$name], 'Process')
    }
}
