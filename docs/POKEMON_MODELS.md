# Scarlet/Violet Umbreon and Espeon

The first Pokemon model package is [pokemon_model_package.json](../config/assets/pokemon_model_package.json).
It selects regular and shiny Scarlet/Violet Espeon (`0196`) and Umbreon
(`0197`). The native imports retain source mesh/material partitions, skeletons,
and 77 animation clips per variant. Espeon has 9,002 vertices and 70 bones;
Umbreon has 5,472 vertices and 55 bones. The shiny imports use their explicit
rare material tables and retain separate rare-color atlases.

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

The four PHLO prefabs are under `content/phlosion/objects`, inside the editor's
cooked content mount. The current Outskirt fixture still draws Wes stand-ins.
Its editor plugin does not implement cooked model preview or game-owned Pokemon
placement, so opening a prefab in that project does not yet render the model.
The editor reports this as an unavailable preview; waiting longer will not load
it. The four published model packages pass the package verifier.
The next integration step is a PokemonCyberpunk editor/runtime path that loads
these PHLO objects, gives them game-owned scenes or preview scenarios, and
qualifies animation, eyes, regular/shiny colors, and materials on OpenGL,
Vulkan, and D3D12. No visual renderer parity claim is made for these models yet.
