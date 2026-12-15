# Scarlet/Violet Pokemon models

The model package is [pokemon_model_package.json](../config/assets/pokemon_model_package.json).
It selects regular and shiny Scarlet/Violet Espeon (`0196`), Umbreon (`0197`),
Poochyena (`0261`), and Mightyena (`0262`). The native imports retain source
mesh/material partitions and skeletons. Espeon has 9,002 vertices, 70 bones,
and 77 clips; Umbreon has 5,472 vertices, 55 bones, and 77 clips; Poochyena
has 5,258 vertices, 72 bones, and 49 clips; Mightyena has 8,548 vertices,
101 bones, and 53 clips. Each shiny variant uses its explicit rare material
table and separate rare-color atlases.

The retained Scarlet 3.0.1 catalog has no Zigzagoon (`0263`) or Linoone (`0264`)
model. They are not included in this package. On 2026-11-08, regular Hoenn
Zigzagoon was successfully extracted from the retained Sword 1.3.2 package
`bin/archive/pokemon/pm0263_00.gfpak`. The earlier search for TRMDL files missed
Sword's GFPAK/GFBMDL format. This source has 52 bones, body and eye textures,
object-space normal maps, and 34 successfully exported native animation clips.
It has not yet replaced the Colosseum Zigzagoon in this game.
The temporary Outskirt battle preview renders this package's regular Umbreon,
Espeon, and Poochyena cooked PHLOs through the same path as the inspector. It
uses recovered Colosseum Zigzagoon, Wes, and Rider Willie for the other slots.
Zigzagoon therefore does not appear as a Scarlet/Violet Character Prefab in
Assets. The original cast, including Zigzagoon, is previewable under
**Models / Colosseum**; see [asset browsing](ASSET_BROWSER.md) for controls and
the recovered exports' material limitations.
The game scene pins three private GLBs and three native PHLO identities.
`tools/Prepare-Battle-Models.py` can fill a missing GLB when the reference
file matches the pinned version. Restore the separate BattlePreview publication
for a different revision, especially Zigzagoon.

## Deferred opponent model work

User direction, 2026-11-08:

- Use Sword's regular Hoenn Zigzagoon as the newer model. Later, explore adapting
  fur textures from a suitable Scarlet/Violet Pokemon to its UVs and materials;
  the donor and final appearance are not selected yet. Convert Sword's
  object-space normal maps correctly when preparing the model for our materials.
- Retarget Colosseum Zigzagoon animations to the Sword skeleton, and Colosseum
  Poochyena animations to the existing Scarlet/Violet Poochyena skeleton. Both
  retargeting tasks are deferred; native Sword/SV idle clips can serve meanwhile.
- Keep these follow-ups here rather than adding planning documents or source
  processing tools to the student Unreal repository. The immediate Unreal step
  only needs all four Pokemon standing in formation and looping their idles;
  Umbreon and Espeon already use their Colosseum-retargeted animations.

## Battle model sizing

The four starter battle models use Colosseum as the size reference. Their
measurements and model identities are in `config/assets/battle_model_sizes.json`.
`tools/calculate_battle_model_sizes.py` calculates a uniform scale from the
geometric mean of the reference-to-model width, height and length ratios:

`scale = ((reference_width / width) * (reference_height / height) * (reference_length / length)) ** (1 / 3)`

Dimensions are the median of 60 samples over the battle idle, measured in metres
before renderer normalization. This balances relative error across three axes
and preserves model proportions. It matches a bounding-box size proxy, not
literal body volume, and does not force identical height or footprint.

The same physical scale is used by both engine authoring paths. Phlosion's
scene value divides it by the cooked model normalization; Unreal's GLB import
already converts metres to centimetres and uses the physical scale directly.
The original Zigzagoon remains in Phlosion at scale 1; Unreal's Sword model is
independently matched to the same species reference. Retargeting or replacing a
model requires remeasurement. This calibration only covers these four species.

Run `python tools/calculate_battle_model_sizes.py --check --check-assets` to
validate scene values and cooked normalization. `--output <path>` exports the
calculated settings for external Unreal authoring; no generation scripts or
calibration machinery belong in the student repository.

The old blanket 1.4 actor scale was an authored setting, not the observed
Colosseum model scale. Captured Umbreon, Espeon and Zigzagoon model/render roots
are unit scale. Poochyena's reference is its extracted unit-scale model;
the retained retail snapshot has a second Zigzagoon in that slot.

## Material and package details

Espeon's native eye base is flat purple. Its pale pupil is recovered from the
retained `pm0196_00_00_eye_msk.bntx` source mask and composed during the offline
source-adapter cook for both appearances. The editor preview matrix checks the pupil
against the surrounding purple eye on all three renderer APIs.

The private source is the retained Scarlet 3.0.1 catalog in the Autochess
research depot. `PokemonSwitchAssetResearch` owns the species/form/appearance
recipe and decoder. [Import-SV-Pokemon.ps1](../tools/Import-SV-Pokemon.ps1)
publishes canonical `.phmodel` and `.animset.json` imports, their binary and
texture dependencies, and cooked `.phlo` objects into this game's own private
asset depot and ignored workspace view. The game builds `PokemonModelCook` from
`PokemonModelSupport`; the tool translates native IR and calls the engine cooker,
then verifies a PHLO round trip. `-SourceProjectDepot` selects a retained private
source snapshot, independently of any game checkout.

```powershell
.\tools\Import-SV-Pokemon.ps1 -PlanOnly
.\tools\Import-SV-Pokemon.ps1
.\tools\Verify-Pokemon-Models.ps1
```

For a fresh checkout, use the [complete asset restore](ENVIRONMENT_ASSETS.md#restore-the-game).
For model-only maintenance, `tools/Restore-Pokemon-Models.ps1 -Apply` copies the published runtime package.
The command verifies existing files and rejects local conflicts before copying
missing files; its default invocation reports what is missing without writing.

The tracked manifest pins the published model, animation-set, and PHLO hashes.
Re-import with `-Force` only when intentionally refreshing the package, then
review and update those hashes. No extracted model, texture, animation, or
cooked binary belongs in Git.

The eight PHLO prefabs are under `content/phlosion/objects`. The launcher also
attaches the shared private publication as `content/autochess`, adding 570 Pokemon
prefabs. The legacy mount name and IDs are preserved. Run
`tools/Attach-Pokemon-Catalog.ps1 -CatalogRoot <publication>` to restore the
ignored junction, or pass `-ModelCatalogRoot` to the launcher. The default is
`D:/ProjectData/Phlosion/PokemonModels/cooked`; `PHLOSION_POKEMON_CATALOG_ROOT`
can override it. No sibling game checkout is required.

The separate [Umbreon Colosseum motion](UMBREON_RETARGET.md) prefab has 83 clips;
[Espeon's seated retarget](ESPEON_RETARGET.md) has 81. Both species have regular
and shiny derivatives, bringing the Pokemon catalog to 582. They preserve the eight canonical variants and are
available for animation review. Their battle roles use the recovered body clips.

The battle's held and launched balls use the Scarlet/Violet standard ball selected
by `config/assets/battle_pokeball.json`: 733 vertices, 1,026 triangles, 512x512
color/normal maps and 256x256 roughness/occlusion maps. Its private, self-contained
GLB is published under `runtime/assets/models/SV_PokeBall` and restored by the
same depot restoration command above. `PokemonSwitchAssetResearch` owns
`tools/assets/export_sv_pokeball.py` and the source/provenance documentation.
`BattlePokeBall` registers the closed model to the captured ball center, radius,
spin and visibility, including the held-ball topology changes. The SV button
axis is +Z; the captured atlas registration uses +X. The adapter rotates between
those bases once when registering each track, for held balls and all four
send-outs. It does not mirror the model or change trajectories. The arrival
contract checks the sampled button direction throughout each flight and requires
it to face the opening camera during all four release windows. The release flash,
particles, audio and camera remain the original packages. This is a standard PBR
material adaptation, not a claim of retail SV lighting. The original rigid
Colosseum prop has no hinged opening motion in these captures.

The engine owns the ordinary model inspector and runtime instance. The optional
`PokemonModelSupport` adapter provides source-specific pose/material interpretation.
Cyberpunk builds `PokemonModelPreviewPlugin.dll` for inspection and
`PokemonModelRuntime.dll` for battle rendering in its own CMake graph. Selecting
a prefab does not place it in the scene.

Native battle rendering uses engine model-provider ABI22. The game collects an
owned pose/material record once per visible actor or afterimage, then supplies
live camera, lighting and motion state to each admitted view. Rebuild both model
runtime and preview plugins with the pinned engine; ABI21 providers are rejected.
PokemonModelSupport remains the source-specific profile, with no new game scene
policy or generic renderer code in that repository.


CMake uses the engine's material composer to assemble its general surface shaders
with the Pokemon-specific extensions and profile into ignored Cyberpunk
outputs. Autochess field/terrain programs are not part of that profile. Source-stage
lighting reads the shared catalog's `probes` directory through
`PHLOSION_MODEL_PROBE_ROOT`. The preview matrix checks Bulbasaur's green and
Espeon's pink Composite palettes to detect missing material interpretation.

After building and staging the editor with `tools/Launch-Editor.ps1`, run
`tools/Verify-Pokemon-Catalog-Preview.ps1`. Its editor matrix checks 582 Pokemon
entries and captures all four game-owned species in both appearances plus
shared-catalog Bulbasaur from Scarlet/Violet and Z-A, including the Z-A source-stage
lighting preset, on OpenGL, Vulkan, and D3D12.
It also covers the six retarget clips and fractional Physical samples. It checks
loaded mesh, skeleton, texture, and frame output, then compares images across
APIs. These representative cases do not qualify every animation or all 582
model appearances. The shared character material profile
also resolves the earlier Z-A Bulbasaur D3D12 appearance difference in these
captures.
