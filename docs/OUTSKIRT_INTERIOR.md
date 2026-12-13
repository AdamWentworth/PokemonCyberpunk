# Outskirt Stand interior

## Main station

Open **Outskirt Stand** (`fixture/scene`) in Qt. Expand **Outskirt Stand →
Interior → Fixtures → Shop → Market island**. Select the island or expand
it to select a single product. Press **F** to frame the selection. Turn off Scene guides
to inspect the lighting. The front and rear doors are siblings of Interior
under Outskirt Stand. Edit **Stand Front Door** and **Stand Rear Door**
for swing speed, trigger size and sound. The **Door Assembly** rows show the
prepared source geometry. The moving doors open automatically in Play.

From the field, approach the stand on the east side of the arena. The front
door is near X 9.52, Z 4.05. Walk straight in and turn left toward the bar.
For the rear exit, aim through the stockroom opening near X 15.56, Z 4.38,
then the rear door near X 17.81, Z 4.27. The room shares the exterior world,
player, inventory and time of day. The follow camera blends into four
editable zones. The entrance takes precedence over the aisle and room.

Face the bartender, booth visitor, traveler or counter patron and press
**E / controller A** to talk. The counter patron has a Yes/No branch.
These conversations use the Unreal map's lines. Stock and the till are
scenery. There is no purchase flow.

### Editing and content

- `config/scenes/outskirt_station_layout.json` stores the placed actors.
  The [editor scene model](EDITOR_SCENE_MODEL.md#outliner-correspondence-with-the-unreal-outskirt-map)
  describes the differences from Unreal. Save a layout copy for experiments.
- `config/scenes/outskirt_stand_residents.json` associates each resident
  preset with its model, idle clip, scale, talk distance and dialogue.
  Move a chair, bench or stool to bring its seated resident along.
  Select the resident directly to fine-tune their position and facing.
- The [prepared packages](ENVIRONMENT_ASSETS.md) supply the shell, imported
  meshes, textures, resident models and compressor loop. `Finished walls`
  uses its mesh for collision so the stockroom opening stays clear.
  The shell supplies perimeter collision, lintels and the roof. Larger
  furnishings use box collision. Individual products are non-solid.
- Expand **Architecture → Storefront glazing** for **Storefront glass**.
  Move the parent to keep the glass with its trim. Four fixed apertures
  in the exterior assembly determine where the windows fit. The glass is
  visible from either side and the storefront remains solid to the player.
- Use **Interior → Lighting → Interior Exposure** to adjust the room in
  stops. The authored exposure volume covers the room only. Small display
  items share the shadows of their shelves and cases. To find a light,
  search for its name or expand its fixture. Try **Bar pendant 1** or
  **Display freezer 1**. Select the light itself to change its output.
  Each bar pendant has two downward cones inside its bulb. One lights
  the counter and the other covers the area near the shade. Both affect
  the bulb and its warm inner reflector. Switch both off to darken it.
  The entrance pendant uses one cone. The combined shade and bulb
  meshes do not cast shadows so they cannot block their own lights.
- Expand a display freezer to select its glass separately. Moving the
  cabinet keeps the panes, light strips and stock with it. The glass
  and shrink wrap are decorative. The case doors stay closed. The
  cabinet handles collision.
- **Outskirt Stand (Rebuild)** remains a separate authoring fixture. The original
  room and its opening sequence are in **Outskirt Stand (Colosseum reference)**.

### What carries over from Unreal

The retail floor uses the room's tile projection, normal map and roughness.
The trim keeps its own UVs. The ceiling grid and structural ceiling have
separate materials. The perimeter shows the painted stripe and worn teal
panels, including behind the bar and the route sign. The stockroom has
three worn wall surfaces. The entry mat has its own normal map. The floor
wear uses the stock atlas. Counters, seating, tables, cases and bottles
use the available surface detail maps. The window stools use the red
booth vinyl. The backbar uses three braced bays with strips set behind
the bottles.
See the [package notes](ENVIRONMENT_ASSETS.md#stand-materials).

All 46 lights remain editable. Five overhead lights stay separate.
The 24 freezer strips form four continuous area lights, one per shelf
height across the three cases. These provide diffuse light. A shadow
or a reflection from a single shared source would span the dividers.
The nine bar uplights form three lines. Each row blends the colors of
its segments. Moving a strip out of alignment can create an extra light.
If edits exceed the available slots, the renderer prioritizes nearby
sources by distance and range. The eight spotlights originate inside
or just in front of their fixtures.

Phlosion uses its own lighting design. Amber pendants light the counter,
three bands backlight the bottles, cyan strips illuminate the display
cases and a coral wall lamp marks the freezer corner. When looking in
from outside, the exterior fixtures keep their slots. The remaining rectangular lights
illuminate the shelves and aisles. The complete set activates indoors.

The front panes, freezer glass, smudges, clear six-pack wraps and
Soda Pop glass and liquid draw against opaque depth. The storefront
and case glass pick up more tint at grazing angles. The bottle uses
a fixed tint and opacity for each layer. These surfaces do not refract
the scene or cast opaque shadows. Each Soda Pop remains one selectable
item. The bottles behind the bar and the floor wear still use opaque or
cutout surfaces. Small products use simplified meshes. Indirect lighting
differs from Unreal.
The exterior sky, weather and signs use the Phlosion station profile.

## Colosseum reference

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
