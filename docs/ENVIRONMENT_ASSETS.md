# Prepared game assets

## Restore the game

From the game root, run the following after obtaining the private depots.
The first command verifies the sources and restores missing files. The second
is a read-only check for a machine that is already set up.

```powershell
py -3.13 tools/game_assets.py restore
py -3.13 tools/game_assets.py verify
```

The [asset catalog](../config/assets/asset_catalog.json) records the files to
restore, the battle scene and the shared model catalog digest. The
[environment lock](../config/assets/environment_packages.json) selects the
station, residents, reference scenes, weather, audio, shaders and Wes.

| Private input | What the game uses |
| --- | --- |
| `Published/` | Pinned releases copied into ignored project folders. Each release has its own checksum and file list. |
| `Assets/pokemon-cyberpunk/runtime/` | The catalog's model files, textures, animation sets and cooked objects in `assets/models` and `content/phlosion`. |
| `BattlePreview/` | The three models named by the battle scene, checked against that scene's hashes. Keep the battle version of Zigzagoon separate from the reference version. |
| `FieldMenus/` | Menu textures, fonts, sound and map data read directly from the depot. |
| Shared Pokémon library | The catalog, objects and dependencies stay outside the checkout. The legacy path `content/autochess` links to that library. |

The first four rows live under `D:/ProjectData/Games/PokemonCyberpunk` by
default. The shared library defaults to `D:/ProjectData/Phlosion/PokemonModels/cooked`.
Use `--depot <game-root>` and `--catalog-root <library>` on either command to
check another machine. For the editor, also pass the matching
`-BattleCastRoot`, `-FieldUiRoot` and `-ModelCatalogRoot`. The shared library
accepts `PHLOSION_POKEMON_CATALOG_ROOT` in both tools.

The full check reads both the depots and the local files, including all the
shared model data. It can take several minutes. A conflict, missing external
file or different catalog mount stops the operation. Preserve local edits
before resolving a mismatch. The command leaves unlisted models in place and
reports their paths. A new import needs a reviewed catalog update before a
fresh checkout can restore it. Pin new model and menu files by their relative
paths and SHA-256 digests. Update the environment lock for new publications
and the battle scene for cast changes.

Run this before configuring CMake so it registers the private tests.
[Source dependencies](DEPENDENCIES.md), the Qt editor build and VFXLibrary
remain separate requirements. The launcher prepares generated material and
effect caches. Optional [browser thumbnails](ASSET_BROWSER.md#local-thumbnails),
experimental blockouts and authoring sources are outside this workflow.

## Environment packages only

Normal Outskirt startup consumes the pinned packages in
`config/assets/environment_packages.json`. It does not run Cyberpunk 2077
extraction or resolve the Blender authoring scene. The initial handoff preserves
all 114 accepted rain/audio/station/vegetation files byte for byte. The same
handoff now includes 39 selected Colosseum runtime files: Wes, supporting cast,
HUD and the old Outskirt reference scene/interior.

Each package pins the SHA-256 of a publication manifest, which lists every file's
path, size and hash. Local receipts live beside the prepared files. Most
packages use `.phlosion`. The main room uses `content/phlosion/Imported`
so Qt can resolve its individual static mesh assets.
Normal preparation verifies an existing receipt; a first restore verifies the
publication before copying. A changed local file is an error, not a reason to
silently regenerate or replace it.

```powershell
py -3.13 tools/asset_packages.py restore
py -3.13 tools/asset_packages.py verify
tools/Launch-Editor.ps1
```

Prepared private content is distributed separately from source. `restore` requires
the publication depot; once staged, `verify` and normal preparation work without
it. Set `CP2077_PUBLISHED_ROOT` to relocate research publications, and
`CYBERPUNK_PUBLISHED_ROOT` for game-authored publications. Both default to
`D:/ProjectData/Games/PokemonCyberpunk/Published`; prepared packages remain outside
the research workspace regardless of their origin. The environment-only commands skip the shared model catalog,
FieldMenus and BattlePreview. Use the full restore above for a fresh checkout.

The station and its matching indirect lighting use `2026-12-12-storefront`.
The room uses `2026-12-13-stand-stock-lod` with 60 placeable static imports,
ten lower-detail versions, four animated character models and the freezer loop. The
foliage and vegetation retain the `2026-12-12-outdoor-layout` releases.
Restore all five when moving from a previous layout.
The lighting bake references the exact station geometry. The two planting
packages share its road and building clearances. Keep local edits backed up
before replacing receipts from an older layout.

```powershell
py -3.13 tools/asset_packages.py restore --replace --id outskirt-station-v1 --id outskirt-indirect-v1 --id outskirt-interior-v1 --id outskirt-foliage-v1 --id outskirt-vegetation-v1
py -3.13 tools/asset_packages.py verify
```

See the outdoor layout for landmark
positions and the distinction between prepared geometry and editable starts.

The private `wes-v004` release installs under `.phlosion/characters/wes-v004`.
Run `py -3.13 tools/asset_packages.py ensure --id wes-v004` to restore or
verify the field and battle model, detail groups, hair guides and field coat
profile. The launcher does this on Windows. Keep all four files together.
Use the [hair fit and detail review](WES_DETAIL.md) to compare a new export
in isolation before changing the package.
When revising the model, verify both motion profiles against the GLB hash,
update the package lock and the ally trainer’s `station_character` binding
in `config/scenes/outskirt_battle_preview.json`, then repeat the
[scene and export checks](TEST_PLAN.md). The original Wes stays in the
reference package.

The game-owned `colosseum-runtime-v1` release installs under
`.phlosion/colosseum-runtime/v1`. Normal launch does not open the Colosseum
research depot, original executable, extracted source binary or reference
screenshots. Their checks happen offline, before publishing:

```powershell
tools/Verify-Colosseum-Sources.ps1 -DepotRoot D:/Projects/Research/Pokemon/Colosseum
```

`config/assets/colosseum_runtime_selection.json` lists the exact prepared files
for this handoff. Publish that explicit selection with the existing offline
`Cyberpunk2077Research/publish.py` utility into a new game-owned release, then
review and pin its manifest hash in the game lock. Preserve the original asset
manifests; do not copy captures, source binaries, earlier model variants or logs.
The publication utility is an offline operation, never a launch dependency.
Every selected GLB in this release embeds its resources.

An explicit `Launch-Editor.ps1 -DepotRoot <research-output>` remains available
for research review and retains source checks. A relocated prepared root with
its publication receipt is verified against the same game lock instead.

## Explicit authoring

Outskirt Stand concepts, reference images, Blender scenes and working exports
live in `D:/Projects/Authoring/PokemonCyberpunk/OutskirtStand`. This is the
physical home of the former Desktop concept folder. The station export defaults
to `04_blender/main_scene_v02/outskirt-stand-main-scene-v02.blend` there.
Character authoring remains separate, under
`D:/Projects/Authoring/PokemonCharacterCreation/Wes`; its `Concepts-and-CC5`
folder contains the former Desktop art ideas and CC5 projects. These working
folders are not runtime dependencies.

`Prepare-Outskirt-Station.ps1 -Force` or an explicit `-SourceBlend` selects Blender
authoring and requires its source references. `Launch-Editor.ps1 -StationSource
<file.blend>` selects that workflow deliberately. Default launches use the locked
scene. To author foliage independently, use `Prepare-Outskirt-Foliage.ps1 -Force`.
It reads verified source catalogs, then applies this game's planting, road/building
clearance, LOD and wind-strength choices. It never imports research Python code.

Prefer a new `-OutputRoot` when exporting for review. Authoring into the default
package intentionally makes it differ from the lock; publish and pin the accepted
revision, keep launching via the explicit authoring path, or restore the locked
revision with `asset_packages.py restore --id <package-id> --replace` after saving
your edits. Ordinary restore refuses to overwrite changed files.

Source decoding and catalog publication live in
`D:/Projects/Research/Cyberpunk2077Research`. Game scene publications belong in
the game publication depot, not the research source repository. Use the explicit
file-selection publisher there as an offline packaging utility, review the result,
and update this game's lock. A normal build or launch has no dependency on it.
Never publish temporary bake caches, logs, `.blend` intermediates or raw captures
as runtime files. The station GLB embeds its textures.

Original package manifests retain their historical input paths as provenance.
Those paths are not followed during launch. New source research belongs in the
research repository; reusable renderer changes belong in PhlosionEngine.

## Verification

```powershell
py -3.13 -m unittest discover -s tests/tools -p test_asset_packages.py -v
py -3.13 tools/asset_packages.py verify
tools/Launch-Editor.ps1 -SkipBuild -Probe -MuteWeatherAudio -Renderer d3d12
tools/Launch-Editor.ps1 -SkipBuild -Probe -MuteWeatherAudio -Renderer vulkan
```

The package tests use synthetic data and need no private depot. Visual changes
still require the existing scene, weather, lighting and API parity checks. Package
integrity alone is not visual or performance qualification.

## Stand materials

The private interior publication has 442 files, including 87 KTX2
dependencies. The storefront import keeps the trim. Its eight pane
triangles are in `stand-window-glass.phlo` for a separate translucent
pass. Each display freezer has a matching pair of panes in
`stand-freezer-glazing.phlo`. The opaque cabinet retains its frame,
shelves and handles. Restore by receipt. The layout cannot reconstruct
these resources from the Unreal map alone.

- The retail floor maps local Z / 14.10 and X / 8.29 to the shop texture.
  Its 276 floor triangles and 64 trim triangles fall on opposite sides of
  the Unreal UV blend. The service wall bake samples three local planes
  at X 8.06, X 5.99 and Z 9.85 m and blends wear over the original
  surface in linear color. The other faces retain their UVs.
- Roughness from packed alpha goes into the green channel. Packed
  occlusion, roughness and metalness use RGB. For the room surfaces,
  invert the Unreal green channel on tangent-space normals. The largest
  floor image is 2048 × 1024.
  Static imports share a 384 MiB renderer budget including repeated
  bindings and mip levels. The on-disk package is about 148 MiB.
  See [stock detail in Play](#stock-detail-in-play) for the drink batches.
- Match the short booth bench to the `Short` variants of all three
  surface maps. They share filenames with the full bench. The window
  stools reuse the booth vinyl for the cushions only.
- The seven market imports use smooth profiles, vertex colors and
  material roughness. Keep their original asset IDs, bounds and pivots.
  The editable glTF files and rebuild script live under
  `05_exports/market_medicines_v01` in the [authoring folder](#explicit-authoring).
  Use a fresh output directory when rebuilding. The script computes
  normals on the full profile before removing intermediate rings.
- Each of the five sprays has 1,896 triangles. Keep the metal head,
  seal with thumb pad, glass and fill in four slots. Only the glass uses
  MASK (0.19 opacity, 0.05 cutoff). The game blends its outer face over
  the opaque fill. Keep the nozzle color local to the tip. Antidote and
  Paralyze Heal use gold. The other three match their liquid colors.
- Potion and Super Potion share a 1,912-triangle shape. The pump and
  recessed nozzle share one slot. The reservoir uses a second slot.
  Room lights supply the highlights. Keep the old painted highlights
  and wear maps out of these seven imports. Check both a close-up
  and a wide view with the freezer stock visible on both renderers.
- Keep Soda Pop as one 155 mm import. The prepared profile follows
  `SM_StandSodaPop` with a blue cap, darker seal and the original
  `T_StandSodaPop_Wrap` print. The heel, cap, seal and both label
  surfaces write depth. Only the bubbles, fill and glass use masked
  materials in Forge. The field renderer draws these parts blended
  using their vertex alpha. Keep the pivot and bounds shared between
  the two passes. A reimport with all eight slots opaque will fail
  the bottle layer check. Restore the matching room package before
  starting an updated editor or runtime.
- On the water bottle the print belongs to the wrapper with UVs
  (zero-based primitive 5). Primitive 4 has a constant UV. For lemonade
  the imported material samples the peach and lemon colors through
  `smoothstep(0.15, 0.28, cos(2π × (u + 3.55v)))`. The prepared texture
  bakes that blend at 256 × 256 in sRGB. Use the frost mask on the
  freezer doors only. The clear plastic packs have a uniform tint.
- The [room lights](OUTSKIRT_INTERIOR.md#what-carries-over-from-unreal)
  use authored linear colors, intensities and ranges. The layout supersedes
  the initial conversion of Unreal lumens.
- Geometry preparation clips the overlapping inner shell and sloping
  subfloor, cuts four storefront openings and turns the metal backing
  panels into frames. The tiled surface sits on the retained apron.
  Rebuild the matching indirect transport after geometry changes.

#### Linked materials

The [slot assignment](EDITOR_SCENE_MODEL.md#borrow-a-material-or-a-texture)
names the imported source model and slot. Rebuild and publish the source
with its dependencies. Keep its mesh even if the last placement is gone.
The review exporter follows the link, stages each required model once
and omits the editor's temporary scene write locks and compiler dependency
files containing machine paths. A map-only assignment
keeps the destination UVs. A changed slot fingerprint suspends a guarded
assignment until the matching geometry returns or the designer revises it.
For unguarded assignments and tints, preserve numeric slot order.

### Stock detail in Play

Scene editing and drafts use the original meshes. Standalone and Qt Play
measure the longer side of each projected bounding box in pixels before
camera jitter. Below 52 pixels the model switches to a smaller version.
It stays there until it reaches 64 pixels. The opaque and transparent parts
switch together. Glass stays in the sorted pass. Lights, collision,
placement, selection and the source material slots stay the same.

| Product | Placed | Full triangles each | Small triangles each |
| --- | ---: | ---: | ---: |
| Soda Pop | 96 | 2,500 | 843 |
| Fresh Water | 120 | 1,569 | 660 |
| Lemonade | 96 | 733 | 308 |
| Five remedies | 78 | 1,896 | 752 |
| Two potions | 36 | 1,912 | 584 |

The ten products account for 715,368 of 829,013 triangles across 581
placements of the 60 static imports. At the small level the same products
total 269,376 before visibility checks. This inventory excludes characters,
landscape, vegetation and the station shell. The next largest contribution
is ten water carriers at 10,680 triangles combined.

- Play groups drinks by product and attachment parent, including each
  six-pack. The largest visible bottle sets the level for that group.
  The camera skips groups entirely outside the view. Both cached levels
  together take up to 55.73 MiB for this layout. The 60 MiB batch limit
  is part of the 384 MiB import budget. Overflow draws individually.
  [Whole-mesh and slot tints](EDITOR_SCENE_MODEL.md#change-a-mesh-color)
  are applied per placement when preparing the case vertices. Changing a
  resolved color invalidates the affected batch. The source stays intact.
- Market stock is culled only behind the verified island backing when
  sight lines to all eight corners of the item cross the inset panel.
  A new island revision disables this shortcut until the panel is checked.
- To rebuild the small models, use `05_exports/stand_stock_lod_v01` under
  the [authoring folder](#explicit-authoring). The companion path is
  `Imported/stock-lod/objects/<full PHLO revision>/<original filename>`.
  A different revision falls back to full detail. A present but invalid
  companion fails validation. Publish both levels together and verify
  the material slots, bounds, texture hashes and normals before pinning.

### Market shelf measurements, December 13, 2026

**Stock detail and visibility.** Standalone on the development PC, GTX 1070, Medium,
1280 × 720, clear at 21:00. The island, freezer and aisle starts use
(X, Z, yaw) of (12.47, 1.90, −90°), (14.95, −2.68, −90°) and
(15.98, 0.69, 180°). Timings in ms compare the previous profiles with
the installed stock changes after skipping 26 frames. The glass column
is the top-level `view-geometry` span for all transparent surfaces.
Triangles compare the selected groups with the same groups at full detail,
after culling. The island panel hid 43 items at the front and 37 in the aisle.

| View | API | Frames | Selected / full | GPU median | GPU p95 | Glass median |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Market island | D3D12 | 67 | 163,368 / 419,636 | 20.42 → 22.02 | 21.93 → 25.53 | 2.15 → 1.89 |
| Market island | Vulkan | 67 | 163,368 / 419,636 | 25.88 → 23.77 | 27.86 → 25.48 | 3.71 → 2.47 |
| Freezers | D3D12 | 47 | 189,696 / 498,648 | 22.25 → 21.37 | 23.27 → 22.45 | 4.13 → 4.04 |
| Freezers | Vulkan | 47 | 189,696 / 498,648 | 26.63 → 25.56 | 27.75 → 27.14 | 5.67 → 5.31 |
| Aisle | D3D12 | 77 | 81,022 / 157,102 | 22.13 → 22.04 | 23.61 → 23.47 | 1.87 → 1.74 |
| Aisle | Vulkan | 77 | 81,022 / 157,102 | 24.84 → 23.46 | 26.05 → 24.84 | 3.07 → 1.99 |

All six glass medians fell. The first D3D12 island run was slower overall.
A back-to-back repeat of the old and new executables gave 21.57 → 20.73 ms
median, 23.39 → 22.61 ms p95 and 2.20 → 1.90 ms for glass. Each image
matched its first run. The overall D3D12 island result is inconclusive.
The player surface alone used 1,307,052 triangles by the island and
849,732 in the other two views. Profile the
[existing head-distance switch](EDITOR_SCENE_MODEL.md#character-review)
with an obstructed camera before cutting additional character geometry.

**Earlier shape and material passes.** The seven profiles total 216,720
triangles over 114 placements before visibility checks. The approved
prototype used 269,856 and the previous textured imports used 517,332.
In the standalone shelf view,
median GPU time from prototype to installed profiles went from 22.17
to 20.81 ms on D3D12 and from 25.44 to 25.90 ms on Vulkan. These short
samples show no consistent frame time improvement across renderers.

Before the profile rebuild, the same view on the development PC (GTX 1070, 1280 × 720,
Medium) used clear weather at 21:00 with the player at X 12.47, Z 1.90
facing the island. The earlier comparison measured the opaque imports
against the first separate glass pass.
Over the last 67 of 93 frames, median GPU time went from 20.82 to
20.78 ms on D3D12 and from 23.55 to 27.67 ms on Vulkan. This sample
covers the shelf view only. The table above measures the updated
transparent pass separately.

## Station indirect transport

The game-owned outskirt-indirect-v1 publication supplies the ordinary station's
indirect-transport.gi, bake request and provenance receipt. Normal preparation
restores/verifies this pinned package alongside the station. Launching does not
run a baker or invalidate the asset because the baker executable was rebuilt.

Explicit authoring uses tools/Prepare-Outskirt-Bounce.ps1 and
PhlosionIndirectBake scene.glb request.json output.gi; Launch-Editor
-StationSource retains that authoring path. Geometry, request, baker and
output hashes are recorded. PhlosionIndirectBake --repack input.gi output.gi
converts an existing v1 or v2 file to the current format without rebaking, checks
the decoded GPU rows bit-for-bit, and requires a new output path. A repack receipt
retains the original bake identity and separately identifies the conversion.

The v2 file keeps small CBOR metadata and explicit little-endian binary record
blocks. It avoids expanding millions of scalar document nodes during loading;
the v1 reader and all topology/material/energy validation remain. No precision,
probe, surfel, terrain, lighting or quality budget is reduced. Keep authoring
payloads out of Git and publish a new hash-pinned release after changing them.

The file contains surface samples, directional bricks, probe visibility and
interpolation, and the distant ground field. Current light, sky, weather and
fixture emission relight these on the GPU. The engine owns these mechanisms;
this game owns the scene extent/density, fixture bindings and update inputs.
The older SH9 preparation is historical calibration data, not the normal station
path. Reprepare after geometry, mapped normal, fixture emission binding or bake
settings change. Keep the prepared file and its receipt together when staging
a game copy. See the [indirect lighting checks](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/agent-work/lighting-foundation/INDIRECT_COMPLETION.md).

## Prepared shaders
The scene-shaders-v1 publication supplies optimized portable HLSL bytecode under
.phlosion/shaders. Launch-Editor restores/verifies the pinned release using the
same asset-package tool as scene content. Vulkan programs remain prepared by the
build. Device/driver pipeline caches live under the user's Phlosion ShaderCache,
not in the published content or research workspace.

For local Vulkan comparisons, check the files that each process actually
resolves. `PHLOSION_VULKAN_SHADER_DIR` takes priority. Otherwise a
`shaders/vulkan` directory beside the executable takes precedence over
the CMake output. This is intentional in an exported review. In a
development tree, copies from an older deployment can survive a rebuild
and cause Qt and the runtime to disagree.

Compare file hashes with `build/generated/vulkan` in the engine and
`build/phlosion-engine/generated/vulkan` in the game, using the actual
build directories. If the generated sets agree, try the failing capture
with that directory selected explicitly. Archive any confirmed stale
copies from the local build directories and rerun with the override
removed. Keep the packaged and project material shaders intact.

The game-owned config/render/pipeline_warmup.json feeds the generated material
profile during CMake configuration. It describes observed material pipeline
variants for the ordinary scene/battle; it does not change rendering quality.
A new shader/material/preset must be collected, prepared and qualified before
publishing an updated scene shader package. Development can compile a
missing program. Release qualification requires zero misses. The
[shader preparation record](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/agent-work/lighting-foundation/SHADER_STARTUP.md)
describes the cooker, cache identities and earlier results. Test both the
normal opening and active effects with `PHLOSION_REQUIRE_PREPARED_SHADERS=1`
and an empty writable cache when qualifying a new package.

### December 12 shader coverage

The [pinned release](../config/assets/environment_packages.json)
`scene-shaders-v1/2026-11-07-all-move-scheduling` contains 874 program
keys. The December 12 station, battle and editor runs requested 97 distinct
D3D12 keys. **48 are missing from that release.** A development build
can still start with the compiler or a warm cache. Before release, qualify a replacement across all supported workflows.

The original 97-key test package passed 13 D3D12
[weather runs](TEST_PLAN.md#sandstorm-battle-effect-visibility-2026-11-06)
with compilation disabled and a fresh writable cache for each process.
A separate **local candidate** uses the engine's
[incremental shader cook](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/agent-work/lighting-foundation/SHADER_STARTUP.md)
with `-BasePackage` pointing at the installed shader directory. It
preserves the 874 existing programs byte for byte and adds the 48 missing
keys. A private publication and restore verified the 922 programs and
their manifest. The installed package and its release pin are unchanged.

With the restored candidate, 13 fresh-cache D3D12 runs in Qt and the
standalone runtime passed under validation with compilation disabled.
The corresponding 12 Vulkan runs loaded the validation layer. The 25
cases covered heavy rain, dust, the opening, move effects and returning
to the overworld. Each used the authored station and V004. The editor
scene-switch trial and the relocated prop test also ran in strict mode.
The final recipe inventory still contained the same 97 keys. This does
not cover every material, pass combination or future build.

The separate loose review launched through its normal Windows
launcher on both APIs. A fresh D3D12 cache without the candidate
required 44 runtime compilations at startup. The candidate contained
all 44 keys. Preserve compiler fallback for this review.

The private publication receipt SHA-256 was
`1705fb06a703d7159a953f97aee6021445523eef41351703a44cc61d486e2922`.
Retain the separate package until release review and explicit publication.

For a new candidate, capture recipes from the enrolled D3D12 workflows
with `PHLOSION_SHADER_RECIPE_DIR`. Write the combined package to a new
directory. Verify its inventory after restore. For each test process set
`PHLOSION_PREPARED_SHADER_DIR` to the restored directory,
`PHLOSION_REQUIRE_PREPARED_SHADERS=1` and `PHLOSION_SHADER_CACHE_DIR` to
a fresh writable directory. Check for missing programs and runtime
compilation. Repeat after changes to shaders, materials or pass variants.
A warm cache can hide incomplete coverage.

### December 13 interior lighting check

With the [stand lighting](OUTSKIRT_INTERIOR.md#how-the-room-is-lit)
and engine `f7079f1`, the opaque lighting pass reads the light at the
pixel it is shading. This changes the compiled shaders. Of 94 D3D12
keys observed in this run, 46 are absent from the 874-key release
and 33 are absent from the December 12 candidate. These counts come
from a different set of scenes and effects than the December 12 run.

A private incremental cook kept all 922 programs byte for byte and
added those 33. The 955-program manifest and every file hash verified.
With a fresh cache per process and runtime compilation disabled, 28
standalone and Qt Play runs covered the bar, fridges, front door, shop
and windows. Another 14 checked weather, battle effects and return to
the field. Both sets passed on D3D12 and Vulkan. Vulkan used the build's
SPIR-V and validation layer.

The normal launcher still uses the pinned release and compiler fallback.
Keep that fallback until a replacement passes full release qualification.
The engine owns compiler policy and cache identity. The editor stages
`dxcompiler.dll` and `dxil.dll` from the Windows SDK build installation.

### December 14 interior and editor checks

For the placement and material trial,
91 D3D12 program keys were observed. The pinned release lacks 51 of
these keys. The previous 955-program candidate lacked 13. An incremental
cook preserved all 955 existing files byte for byte. The 968-program
candidate passed the hash and recipe checks.

With a new writable cache per process and runtime shader compilation
disabled, five standalone and three Qt D3D12 checks passed. These covered
the shelf and freezer views, door, dust, heavy rain, encounter and
return, plus Scene and Play. At startup Scene reported 145 prepared
hits and each Play run reported 147. There were no writable hits or
source compilation attempts. The private candidate covers this sample.
It has not been qualified as a package release. Keep the current pin and
development fallback.

## Completed foliage publication - 2026-11-04

Vegetation package IDs keep their v1 names for stable lock identity; their
payload schema is v2. The 2026-11-04-foliage-complete catalog/game releases
contain five atlas sets with authored color/surface mips, RGBA/AO/profile inputs,
12 mesh LODs including both eight-view distant shrubs, and unchanged placements.
Install them with the matching engine/game and prepared shader release. Old v1
payloads are rejected explicitly. Research recipes accept decoded inputs;
ordinary launches use only verified immutable publications.

## Layered station surfaces

The station package carries layered-materials/materials.json, its explicit
RGBA8 mip payloads, and scene-lods.json. Generic evaluation, upload/lifetime,
glTF binding and LOD selection belong to the engine. The game owns masks, tint,
road paint and the 108 accepted rock placements. Ground, road, shoulders and
court share one spatial layered material so their geometry boundaries do not
introduce different texture phases. High-resolution masks cover the narrow
road/court; lower-resolution ground coverage persists to the horizon.

Prepare-Outskirt-Surfaces.ps1 takes an unmodified exported station, original
ground/road/rock maps and three microblend DDS inputs, and writes a separate
prepared station. It prepares masks and mip chains, restores original rock UVs,
creates three shared rock LODs and removes retired baked textures. The complete
station authoring entry calls it automatically. Never feed its output back as
the unmodified base. Normal launch only restores the pinned publication.

The material manifest/provenance, authoring recipe hashes and every published
output are included in the station cache check. Changing geometry or layers
invalidates indirect transport; run Prepare-Outskirt-Bounce.ps1 before
publishing the matching station and indirect packages. The former static
collision and encounter layout remain unchanged.
