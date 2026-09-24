# Scarlet/Violet Umbreon and Espeon

The first Pokemon model package is [pokemon_model_package.json](../config/assets/pokemon_model_package.json).
It selects regular and shiny Scarlet/Violet Espeon (`0196`) and Umbreon
(`0197`). The native imports retain source mesh/material partitions, skeletons,
and 77 animation clips per variant. Espeon has 9,002 vertices and 70 bones;
Umbreon has 5,472 vertices and 55 bones. The shiny imports use their explicit
rare material tables and retain separate rare-color atlases.

Espeon's native eye base is flat purple. Its pale pupil is recovered from the
retained `pm0196_00_00_eye_msk.bntx` source mask and composed during the offline
Forge cook for both appearances. The editor preview matrix checks the pupil
against the surrounding purple eye on all three renderer APIs.

The private source is the retained Scarlet 3.0.1 catalog in the Autochess
research depot. `PokemonSwitchAssetResearch` owns the species/form/appearance
recipe and decoder. [Import-SV-Pokemon.ps1](../tools/Import-SV-Pokemon.ps1)
publishes canonical `.phmodel` and `.animset.json` imports, their binary and
texture dependencies, and cooked `.phlo` objects into this game's own private
asset depot and ignored workspace view. The current authoring step borrows the
Autochess `PhlosionForge` executable; its native cook verifies a PHLO round
trip. It does not add an Autochess runtime dependency to PokemonCyberpunk.

```powershell
.\tools\Import-SV-Pokemon.ps1 -PlanOnly
.\tools\Import-SV-Pokemon.ps1
.\tools\Verify-Pokemon-Models.ps1
```

On a fresh checkout with the private Cyberpunk depot restored, run
`tools/Restore-Pokemon-Models.ps1 -Apply` to copy the published runtime package.
The command verifies existing files and rejects local conflicts before copying
missing files; its default invocation reports what is missing without writing.

The tracked manifest pins the published model, animation-set, and PHLO hashes.
Re-import with `-Force` only when intentionally refreshing the package, then
review and update those hashes. No extracted model, texture, animation, or
cooked binary belongs in Git.

The four PHLO prefabs are under `content/phlosion/objects`. The launcher also
attaches the sibling Autochess private cooked content as `content/autochess`,
adding its 570 Pokemon prefabs without duplicating the payloads. Run
`tools/Attach-Autochess-Pokemon-Catalog.ps1` to restore the ignored junction
directly, or use the normal Phlosion project picker, which runs the launcher.
The mount requires the Autochess private content tree on this machine.

The editor's optional asset-preview provider uses Autochess's
`PokemonPrefabPreview` implementation for both mounts. This gives Cyberpunk
the same Character Prefab viewer, with animation, lighting, and material
controls, while the Outskirt fixture remains the Game-view runtime. The
provider is a temporary cross-project bridge; the reusable viewer still needs
to move into PhlosionEngine. Selecting a prefab does not place it in the game
scene.

The Autochess world-material profile and generated shaders are also required
for the viewer's Composite mode. `tools/Launch-Editor.ps1` stages them into
ignored Cyberpunk paths before opening the editor. Without that profile,
models can decode with valid texture counts yet render nearly white. The
preview matrix checks Bulbasaur's green and Espeon's pink Composite palettes
to catch this.

After building and staging the editor with `tools/Launch-Editor.ps1`, run
`tools/Verify-Pokemon-Catalog-Preview.ps1`. Its editor matrix checks the 574
asset entries and captures Espeon and Umbreon in both appearances plus
Autochess Bulbasaur from Scarlet/Violet and Z-A, including the Z-A source-stage
lighting preset, on OpenGL, Vulkan, and D3D12.
It checks loaded mesh, skeleton, texture, and frame output, then compares the
images across APIs. This qualifies these seven representative previews, not
every animation or all 574 model appearances. The Autochess material profile
also resolves the earlier Z-A Bulbasaur D3D12 appearance difference in these
captures.
