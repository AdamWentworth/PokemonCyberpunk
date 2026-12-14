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
  Each bar pendant and the entrance pendant has one downward spotlight
  inside its bulb. Change the light's intensity or color to update the
  bulb and brass reflector. Turn it off to darken both. The combined
  shade and bulb meshes do not cast shadows. The wall cage has its own
  coral light.
- Expand each **Bar counter** section for its rail light. These three
  controls replace the extra lights formerly inside the bar pendants.
  Their light stays low across the panels, stools and floor. Moving the
  parent moves its rail.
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
wear uses the stock atlas. Counters, seating, tables, cases and drink bottles
use the available surface detail maps. The window stools use the red
booth vinyl. The backbar uses three braced bays with strips set behind
the bottles.

The market island carries 114 individually selectable items. Antidote
is gold and Paralyze Heal is pale yellow. Awakening is cyan, Burn Heal
green and Ice Heal pink. These five remedies share a metal sprayer
with a thumb pad and a recessed nozzle.
Each clear reservoir surrounds a separate colored fill. Potion has a
white pump and purple reservoir. Super Potion has a yellow pump and
coral reservoir. The seven items use smooth rebuilt shapes with vertex
colors. The warm and cool lamps supply the highlights across the shelf.
See the [package notes](ENVIRONMENT_ASSETS.md#stand-materials).

### How the room is lit

The lighting takes cues from Cyberpunk 2077's shop freezers and
roadhouse interiors. A pair of short lights in each cabinet separates
the stock from its neighbors. Narrow amber light on the bar contrasts
with the cooler light on the shelves and floor. Phlosion sets the
colors and output for this room.

The 46 light controls in the Outliner fit 20 direct lights in the room.
The renderer uses four point slots and sixteen area slots. One spotlight
uses a small directional face in an area slot. The exposure volume,
sun and sky are separate.

| Fixture | Controls | Direct lights | Effect |
| --- | ---: | ---: | --- |
| Ceiling tubes | 5 | 5 | Cool work lights over the tables, stock and cases, warm light at the entrance. Four use soft shadows. The retail fill reaches under the shelves. |
| Pendants and cage | 5 | 5 | Warm pools and a red accent by the stockroom. |
| Display freezers | 24 | 6 | Two short sources per cabinet aim down and in. The upper one is greener, the lower one bluer. |
| Backbar | 9 | 3 | Amber, pink and cyan uplights behind the bottles. |
| Counter rails | 3 | 1 | A low amber wash across all three sections. |

Straight runs combine by emitting area. Moving or turning a strip out
of alignment can split a run. Dimming a segment lowers the combined
output and its own lens. For example, switching off the middle third
of a straight backbar strip dims the whole band. Two controls on one
under-shelf lens share its glow. When extra lights exceed the room
budget, area lights compete by distance relative to range.

The cabinet lights have a wide cone, short reach and a limit on how
bright they get at close range. Transparent surfaces receive 19% of
the cabinet light so the panes, wrap, liquid and bottle don't build
up a white layer. The short accents stay out of fog, shadow maps and
indirect lighting. The forecourt still contributes indirect light
when viewed from indoors.

From the street, the canopy and exterior signs retain their lights.
Through the glass the three cases share an upper and a lower source.
The remaining slots cover the main room's four ceiling tubes, the
backbar and the rail. Idle point slots can light the pendants.

At an open doorway, the stockroom tube takes the rail's slot and
the entrance pendant and wall cage take priority over the bar spots.
Forecourt light fades over the last 1.5 m as the camera approaches
the threshold. The room's indirect lighting continues across the
threshold. Exposure blends in stops over the first half metre at
either end of the stand's exposure volume.

The front panes, freezer glass, smudges, clear six-pack wraps, remedy
glass and Soda Pop glass and liquid draw against opaque depth. The
storefront and case glass pick up more tint at grazing angles. Bottle
opacity stays fixed. [Material Tint](EDITOR_SCENE_MODEL.md#change-a-mesh-color)
can multiply the RGB of one bottle surface or the entire placement.
These surfaces do not refract the scene or cast opaque shadows. Each
bottle remains one selectable item.
The bottles behind the bar and the floor wear still use opaque or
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
