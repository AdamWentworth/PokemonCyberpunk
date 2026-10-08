# Outskirt Stand interior

Walk up the exterior ramp and through the doorway to enter. Approach and face
a resident, then press **E / controller A** to talk. E, Enter or A reveals and
advances the text. Arrow keys/D-pad choose Yes/No; Escape/B cancels ordinary
dialogue or chooses No at a prompt. Walk back through the doorway to leave.
Escape/Start opens the existing field menu when a conversation is closed.
Yes/No uses the recovered retail menu 0x12: curved silver frame, translucent
center, original font and red Poké Ball selector. It stays above the dialogue's
left margin at wide aspect ratios; choice behavior is unchanged.

The counter patron, shopkeeper, male visitor, female visitor and seated Rider
Willie use recovered field models, placements and passive animations. The fixed
interior camera uses the angle, distance and lens measured in Dolphin. Orbit
controls remain outdoor-only. R/Back returns Wes to the current room's entry;
F6 restarts the outdoor opening preview.

## Ownership and persistence

`OutskirtInterior` owns location/dialogue policy and uses the engine's
`SequencePlayer`. `ExplorationSession` switches between collision worlds at the
black midpoint of the doorway fade. The same party, inventory, menus and opening
state survive entry/exit. Battle and world-map triggers run outside. Residents
block movement, and conversation input cannot start a battle or open the menu.
Held confirmation cannot consume successive text pages.
Doorway placement settles the capsule onto the local floor/ramp; the wider
capsule rests slightly above the retail point used for Wes's feet.

`ExplorationPresentation` loads the room/residents with the field and prepares
their GPU resources on its first draw. Game material hook 240 preserves vertex
colors and the room's backface cutaway with a diffuse carrier, composed alongside
PokemonModelSupport's character profile. No engine changes are needed. The
dialogue and resident animation clocks freeze on pause/loss of Game input during
conversation. Generic collision, camera, input, animation and rendering remain
engine services.

The D3D12 fragment is inserted at the composed shader's final output. A separate
texture-sampling early return caused FXC to corrupt the existing character/sky
path. CMake validates the upstream output marker before inserting the fragment;
the image oracle compares D3D12/Vulkan against the accepted OpenGL viewport.

## Private inputs and source limits

The launcher enables `config/scenes/outskirt_interior.json` and the private
`<DepotRoot>/OutskirtInterior/interior.json` package. Recovery instructions and
evidence are in `PokemonGCAssetResearch/docs/OUTSKIRT_INTERIOR.md`. Restore this
package before launching; `-SkipOpening` selects the isolated outdoor fixture.
No extracted models, collision or dialogue are committed here.
The choice UI also requires `<FieldUiRoot>/choice/manifest.json` and `choice.png`,
published by the research repository's `recover_field_choice.py` from its verified
retail texture capture. The same research document records that reproduction.

Initial retail dialogue branches are implemented, including both Yes/No prompts.
Campaign flags, shopping transactions and the introductory TV news event are not
part of this room/dialogue feature. Outdoor Willie remains in his existing
preview position; the room presents his recovered indoor placement. Full
campaign relocation is not implemented.

This bounded material conversion preserves vertex shading but does not reproduce
the complete TEV/lighting pipeline. The additive doorway/booth glow overlay is
omitted from the static derivative: making it opaque obscures Wes. Animated TV
content and ambient steam are also not reproduced.

## Verification

`CyberpunkOutskirtInterior` tests portals, transitions, every resident, repeated
conversations, held input, pause, cancellation, choices and invalid packages.
`CyberpunkOutskirtInteriorAssets` checks room inventory, collision support and
actual skeletal motion in every selected clip.

`tools/Verify-Outskirt-Interior.ps1 -OnlyPhase <phase>` runs input through runtime
and editor on OpenGL, Vulkan and D3D12, then checks scene, resident, dialogue and
location state. Phases are defined in `tests/outskirt_interior_phases.json`;
evidence is under `artifacts/outskirt-interior`. Optional filters are
`-OnlyRenderer`, `-RuntimeOnly`, `-EditorOnly` and `-Aspect 21x9`.
