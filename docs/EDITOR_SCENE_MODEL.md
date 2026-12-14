# PokemonCyberpunk editor scene model

The Colosseum reference launcher enables the [Outskirt departure scene](NARRATIVE.md) when Wes walks
near the stand; it does not start at spawn. Its
game-owned narrative configuration supplies the opening cast, dialogue,
cameras and revised Wes/Willie placement. After it finishes, the same field
session and Willie battle remain playable. `-ColosseumOutskirt -SkipOpening`
selects the older isolated encounter fixture. The default detailed station has
its own [walk-in shop and bar](OUTSKIRT_INTERIOR.md#main-station). The opening
sequence and separate recovered room belong to the reference scene.

Crossing the stand's recovered horizontal exit edges opens the [world map](WORLD_MAP.md).
Outskirt Stand is currently its only destination; returning preserves the field
party and opening progress and places Wes safely back at the field spawn.

`phlosion.project.json` is the game's editor project descriptor. It uses the
`pokemon-cyberpunk` project ID, `PokemonCyberpunk` display name, and
`content/phlosion` mount, following the project convention used by
PokemonAutochess.

The authored startup entry is **Outskirt Stand**. Normal project-picker and
`Launch-Editor.ps1` launches reopen the last location that finished drawing
in Qt. The detailed station assembly opens first on a fresh profile.
Windows project-picker launches keep `cyberpunk-launch-*.stdout.log` and
`cyberpunk-launch-*.stderr.log` in the editor's state directory.
**Scene / location**
above the viewport switches between **Outskirt Stand**, **Outskirt Stand
(Colosseum reference)** and **Outskirt Stand (Rebuild)** in the same editor
session. Switching stops Play. Choose the Game tab and press Play to explore
the selected level. The reference retains its opening sequence and interior.

**Rebuild** is the Qt workflow test scene. Its checked-in layout starts on
an empty grid. Reopening the scene restores any saved edits. Choose
**Landscape Mode → Manage**
to create the ground. Changes save to `config/scenes/outskirt_rebuild_layout.json`.
The Content Browser can supply individual assets when placed. To test walking,
drag **Wes Pawn** from **Place Actors** onto a walkable surface. Select it in the
Outliner, enable **Use as player on Play** in the Inspector, then press **Play
Game**. Play uses the pawn's placement and movement settings. **Player Start**
records a spawn location. The rebuild has no configured default player or
party menu. Use **Outskirt Stand** and **Outskirt Stand (Colosseum reference)**
for comparison. The explicit
`Launch-Colosseum-Outskirt.ps1` shortcut starts there using `--scene=outskirt/colosseum`.
`Launch-Outskirt-Blockout.ps1` retains the earlier development blockout separately.
The launcher's ignored location catalog resolves private asset paths. Each
selection constructs its own collision, profile, field and battle presentations;
the rain owner holds the immutable profile used by fixtures, surfaces and
acoustics. The old scene stays intact if loading its replacement fails, and old
GPU scopes release after a successful replacement. No process settings are
mutated when switching. The
`fixture/scene` ID and `CyberpunkEditorPlugin` binding are required by
the game-owned preview. The cooked scene path is a catalog placeholder;
the Game view receives its outdoor environment from the prepared Blender export
(or research depot for the reference), and characters, recovered HUD and game VFX through
`tools/Launch-Editor.ps1`.

## Place an imported static mesh

In **Outskirt Stand** or **Outskirt Stand (Rebuild)**, import a static
glTF or GLB from the Content Browser into the `fixture` mount. Select
the **Static Mesh** under **Imported** and choose **Add to Scene**, or
drag the mesh into Scene. Aim at the top of a shelf or a floor. A drop
uses the nearest supported mesh surface or landscape under the cursor.
It preserves the exact point on a level mesh, including its height.
Side and underside hits on meshes are rejected. If there is no surface
hit, the ground grid is still available. The Colosseum reference stays read-only.
See the [Forge workflow](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/DEVELOPMENT.md#import-a-static-model)
for supported materials and source checks.

Each placement is a separate actor. Its origin is the bottom centre
of the baked bounds. Check its height and the space around it. The drop
does not test whether the whole footprint fits. Collision
starts disabled. Enable it and check the box dimensions in the Inspector
when the object should be solid. The mesh uses its cooked materials.
Instance tint, transform and collision settings remain in the layout.
Pitch, yaw and roll rotate around X, Y and Z respectively. Rotation
also affects picking, box collision and mesh paint. Older yaw-only meshes
load with zero pitch and roll.

### Change a mesh color

In **Selection Mode**, select one imported prop. **Static Mesh** shows the
source path, full-detail triangle count and number of material slots.
**Source materials** lists the imported slots, triangle counts and any
local or shared color overrides.
These figures describe the loaded source. A frame can use a lower detail
level, hide the prop, or draw it in several passes.

1. Select **Market Super Potion 1**. Choose **Select Same Mesh (18)** to
   include every placement of this exact cooked asset in the scene, even
   disabled copies. This can span several shelves. Select objects directly
   in the Outliner to limit the change to a particular row.
2. Open **Material Tint**. Under **Surface** choose **Whole mesh** or a
   numbered material. Slot choices require a selection of the same imported
   mesh. A preview shows the original base texture or a swatch sampled
   from untextured vertex colors. On the current Super Potion, slot 0 is
   the sprayer and slot 1 is the bottle body. Check the slot number and
   triangle count when several surfaces share one texture.
3. Choose **Create a shared tint**, give it a name and pick a color or enter
   six sRGB hex digits. Apply. Reopen one member, pick the same surface and
   choose **Edit shared tint**. Check the total linked uses. A single name
   can link whole meshes and individual slots, even on other assets. Use
   **Use an existing tint** to add members.
4. To make an exception, choose **Change selection only** and pick a color.
   **White** removes the local multiplier at the chosen level. **Unlink and
   keep colors** drops the link without changing the appearance. Undo and
   redo cover all affected colors and links in one step.

The texture, vertex color, slot tint and whole mesh tint multiply in linear
RGB. Two tints on one surface both apply. White at both levels leaves the
current material untinted. To clear a borrowed finish, use **Restore
Imported**. Tint can darken color channels. It preserves alpha,
emission, surface roughness and the source texture. A label can be recolored
independently only if the model gives it its own material. The existing
**Edit Actor Links** opaque material override applies to supported station
parts.

Shared names are case-sensitive, up to 64 UTF-8 bytes and local to one layout.
Each placement stores its resolved color and optional `shared_tint` name.
Slot overrides live in the optional `material_tints` list on the actor. Each
record holds the zero-based `slot`, linear RGB `tint` and optional
`shared_tint`. Linked colors must agree. The whole-mesh RGB fields are
read-only while that level is linked. The last unlink or deletion removes
the name from the list. The authored station ships with no tint assignments.

Changing the mesh asset clears slot tints and material assignments. Undo
restores both. Slot tints follow the numeric index. If a reimport changes
the meaning of an index, review its tint manually.

### Borrow a material or a texture

1. Select one or more placements of the same imported mesh. Choose
   **Assign Material**. Check **Show affected placements** for the exact
   IDs and pick the **Target slot**.
   **Select Same Mesh** can affect other shelves and disabled copies.
2. Choose **Base color map only** for a label or **Full material** to
   borrow the maps and surface properties together. Search the scene's
   imported materials by mesh, slot or name. Check the thumbnail. The
   source must be a compatible opaque surface. Glass, alpha masks,
   unlit materials and layered surfaces are outside this workflow.
3. Select the source and choose **Assign**. Check under the room lights
   in Play. The target keeps its UVs, baked vertex colors and tints.
   A mismatched UV layout can stretch or crop the new texture. The
   picker reads the original source slot, even if another placement
   has edits of its own. Use **Restore Imported** for the chosen slot,
   or Undo to restore the previous mix across the selection.

The picker starts with materials used by this scene. For a new finish,
publish a static mesh in the fixture mount, then choose that mesh under
**Source**. Its slots load when selected. No placement is needed. Cancel
leaves the scene and its dependencies alone. Assign checks the published
version again and adds the source to the scene dependencies. It then
appears under **Materials in this scene**. Keep the published source
available while any placement links to it. Review exports follow the link.

Each optional `material_overrides` entry records `slot`, `source`,
`source_slot` and `part` (`material` or `base_color`). New assignments
also store `target_geometry` and `source_geometry`. A missing map for
a color-only link, an incompatible slot or a changed geometry fingerprint
deactivates the assignment. The object then shows its imported material.
Reopen **Assign Material** to review, reassign or restore it. Older
entries without fingerprints still use slot numbers. Keep the material
order stable on reimport, especially where two slots have identical
positions and UVs. Treat a changed triangle order as a reason to review.
A missing source file is a broken scene dependency and must be restored.

### Pick a prop behind glass

In Scene, press **G** to hide guides and click directly on the visible
surface of a placed bottle. The editor tests the placed mesh, even when
the renderer draws a whole row together. A normal pick looks through
window panes, freezer glazing, surface smudges and six-pack film when
there is another mesh behind them. To move the pane itself, Shift-click
and choose **Display freezer 1 glass**. Shift-click also lists the
objects behind a shelf in depth order. Hover a name to see its ID.
Hold Ctrl to toggle the chosen object or press Escape to cancel the menu.

Show guides again to pick light and camera markers. A nearby marker can
take priority when guides are visible. Brushes keep their own shortcuts.
These picks test rigid mesh triangles, including masked areas. They
do not use the final color or depth buffer. Use the Outliner for
characters and prepared scenery.

### Inspect collision and door travel

Select one or two objects and choose **Show Selected Collision** from
the Outliner menu or **View**. Press **G** to hide the ordinary placement
guides. The outline stays visible through the model. Look from at least
two angles to judge depth.

- **Cyan** follows the solid. For **Market island**, change a collision
  half size in the Inspector. The box starts at the base and follows
  rotation and uniform scale. Half sizes are in local metres. Turn off
  **Solid collision** to remove the box. Use Undo to restore it.
- For **Stand Front Door**, **amber** marks the fully open panel and the
  path of its bottom outer edge. **Purple** marks the approach trigger.
  Change the swing and check both ends. The trigger stays in world axes.
  Use **Check Placement** to check stock along the swing.
- **Finished walls** uses the imported collision triangles, so the
  stockroom opening stays clear. Select it to see the edges, including
  corners around openings. Its box half sizes are hidden. Blockout
  primitives also use their geometry. The preview omits flat seams.

The outline reads the current placed actor, including its draft during
a move. It also shows placed sphere and box triggers and unpossessed
character capsules. It does not display the player's controller,
landscape or baked encounter collision. Leave the actor camera before
inspecting a shape. Switching the preview on or off makes no scene edit.
Check the passage in Play after moving a fixture.

### Test the layout in Walkthrough

In the main station, stop Game and choose **Walkthrough (no battles)**
in the scenario list. Press F8 to walk the same floor, test the door and
look at the stock under the room lights. The field still simulates
movement, weather, the camera and collision. Interactions that request
a battle are ignored. Press Shift+F8 to return to Scene. Preview movement
does not move the authored player start.

To check one spot, stop Game. In the main station's Scene view,
point down at clear floor near the fixture, Shift-click and choose
**Walk From Here**. This selects Walkthrough and starts it immediately,
facing along the horizontal direction of the pick. The editor checks
the collision surface and room for the player. A wall, a steep slope
or a tight gap can disable the action. The visible mesh may have
different collision, especially if you turned off collision on props.

Press Shift+F8 to stop. Walkthrough stays selected. An ordinary F8
starts at the saved player start again. The temporary position is
never written to the layout.

To test the encounter, choose **Outskirt Stand** and press F8. The
first run prepares the battle. You can then switch between the two
previews without paying that cost again while the scene stays ready.
Walkthrough leaves already loaded battle resources available. For a
cold layout check, launch with `tools/Launch-Editor.ps1 -Walkthrough`.

### Stock a shelf

1. Drop one mesh on the shelf, adjust **Uniform scale** and rotation,
   and put it in an Outliner folder. Leave collision off for small
   decorations. Make the shelf solid if it should stop the player.
2. Choose **Edit → Repeat Selection…**. For 14 items along world Z, enter
   13 extra copies. Choose **Along +Z** and enter an **Edge gap** in
   metres. To step the origins by 17 cm instead, use **Manual offsets**
   of 0, 0, 0.17. Check the preview. Create the row or cancel. The copies
   keep the folder and settings and have independent IDs. Undo removes
   the whole row of copies in one step.
3. Right-click a folder and choose **Select Contents** to include its
   descendants. With a filter, **Select Matching Contents** narrows the
   selection. Press Enter in the filter to select all matches in the
   scene. Include the shelf and its stock when moving both.
4. Drag the **Move** handle. Use **Snap** or hold Ctrl after starting
   the drag to snap the shared offset and keep the spacing. Escape cancels.
   **G** in Scene toggles the guides for a clearer view. Check Play and
   reopen the layout before treating the room as finished.

For an existing row, use **Edit → Arrange Selected Objects**. Choose a
world axis. Align the measured edges or centers, choose **Equal gaps
within span** for three or more items, or use **Fixed gap from low edge**
to fit a specific spacing. The measurements follow the rotated and
scaled triangles. Keep different levels or opposing rows separate.

To lower floating stock, select the items and use **Edit → Snap to
Surface** or press **End** in the Scene viewport. The editor casts down
from the center of each measured footprint at the mesh's lowest height.
For the tilted rows it starts at the bottom pivot so it reaches the top
of the shelf. It measures the drop to the plane of the first suitable
opaque support or terrain. Contact within 2 mm stays put. A steep hit, a
moving support or a missing surface cancels the entire edit. Select
enabled static imports and leave their supports out of the selection.
An item with attached children cannot snap. The command preserves X/Z,
orientation, scale and links. Undo restores the whole batch.

For a crowded row, open **Edit → Check Placement** before lowering it.
The **Gap** column is in metres. Contact within 2 mm reads as zero.
The edge check samples the rotated base in eight directions and tests
the spans between those points against the shelf angle. The base uses
vertices within 2 mm of the bottom in the object's own axes. Upper
projections such as spray nozzles still count for clearance. A lower shelf under an
overhang cannot fill in the missing support. **Preview Snap to Surface**
repeats the check at the proposed positions. **Select Flagged Objects**
discards the preview and picks those objects in the Outliner.

To inspect a door warning, turn off the snap preview and select the
flagged row. Choose **Door swing** for the door you want to inspect.
**Frame Pair in Scene** selects the prop and door, frames them together
and enables **Show Selected Collision**. Nothing is saved. A bottle
without collision has no cyan outline. Use the amber arc to compare
its visible shape with the door travel. Press **F** to reframe after
orbiting. Select just the prop before you move it.

In Perspective the pair opens in a cutaway. This can reveal the stock
behind an exterior wall when the camera is outside. The nearest corner
of the selection limits the cut, so a wall between the two objects can
still hide one. Orbit to check from the side. Click **Exit Cutaway** to
see the same angle with the foreground restored. For another selection
of one or two objects, use **View → Clip Foreground to Selection**.
Use Walkthrough to check the actual route and lighting from inside.

The clearance check looks for coincident copies and mesh faces crossing
inside a slightly inset, oriented box. It includes glazing. The door
swing check uses conservative bounds. Gaps between samples, coplanar
faces, very shallow crossings or a completely enclosed object can
escape detection. Review the shelf from the side, then
walk past it and open nearby doors in Play. **Save Snap** saves the
preview as one undo step. **End** remains the direct center-based snap.

Repeat is available for mesh-only actors. A layout can hold up to 768
placed actors within a 192-slot budget. Repeated non-solid mesh-only actors
with the same asset path share one slot, including disabled copies.
Each solid mesh, light, pawn or actor with other components costs its own
slot. Prefab and light limits still apply. Rect light width and height
accept 0.01 to 10 metres, including narrow 0.055 m fixtures.

### Revise a shared import

Use **Reimport Model** to revise every instance sharing that mesh.
Qt refreshes the open scene after a successful reimport. If a reload
fails, the old scene snapshot stays visible. Correct the asset before
reopening. After a command-line reimport, reopen the scene. Check
placement and collision after a geometry change because existing actor
boxes retain their authored dimensions.

The saved reference is the complete `content/phlosion/Imported/objects/…`
path. Keep this folder and `Imported/dependencies` with the project.
A [review export](../tools/export_outskirt_review.py) uses
`PhlosionSceneEdit` to resolve current dependencies, including linked
materials on models with no remaining placements. Pass a saved
Rebuild layout with `--layout` to test that layout in a review copy.

## Mesh Paint

Open **Mesh Paint Mode** from the top-left dropdown. Choose **Dirt**,
**Soot**, or **Wear**, then set the radius and strength in the left dock.
Drag across a supported surface. The ring shows where the brush can
paint. Switch to **Erase** or hold **Shift** while dragging to remove paint.

The outskirt wall shell, foundation, forecourt, road, and placed static
mesh actors accept surface paint. Paint follows the individual actor
when it moves or rotates. The scene stores the dabs separately from the
source meshes, so each stroke can be undone, reopened, and seen in Play.
Terrain layers are edited from Landscape Mode.

## Modeling

Choose **Modeling Mode** from the top-left dropdown. Pick **Block**,
**Platform**, **Road**, **Wall**, or **Ramp** in the left dock. Set grid
spacing, base elevation, and height, then drag across the viewport grid.
A wall is one grid cell thick. A ramp rises from the start of the drag
toward the end. The base elevation sets a flat work plane, so raise it
when building above the forecourt or on top of another piece.

Releasing the mouse saves and selects the new actor in the Outliner. Press **Escape** to cancel a drag. Keep
**Solid in Play** enabled for walkable surfaces and blocking walls.
Use **Selection Mode** and Details to move, resize, rotate, tint, or
delete the finished actors. Undo and redo apply to each placement.

## Foliage

Choose **Foliage Mode** at the top left. The left dock lists the available
**Desert Scrub** and **Desert Stone** types with their painted counts. Check
the types to use, or drag a supported asset from the Content Browser to add
it to the palette. **Paint** scatters copies as you drag, **Single Instance**
places one per click, and **Erase** or **Shift + drag** removes painted copies
of checked types. Brush radius, density, scale range, and random rotation
control the stroke. Enable **Landscape** or **Ground** to choose surfaces.

A completed stroke saves to the scene and supports undo and redo. Press
**Escape** during a drag to cancel. Painted copies appear in the Outliner,
follow edits to the terrain beneath them, and are visible in play. Existing hand-placed and generated dressing is outside
the erase brush.

## Moving around in Scene

**Perspective** is the default. Hold the right mouse button and drag to look
around. Keep it held and use W, A, S, D to fly, or Q and E to move down and up.
Scroll while holding the button to change flight speed. Select an object and
press F to frame it. Alt and left drag orbits the framed object. Middle drag
pans, and Alt and right drag dollies toward or away from the focus point.

The viewport's **Perspective / Plan** selector switches to the overhead
layout when you want to edit the station on a flat view. Use middle or right
drag to pan the Plan and the wheel to zoom.

## Landscape

Choose **Landscape Mode** from the top-left mode selector. Its tools open in
the left dock alongside **Place Actors**. Choose **Selection Mode** to return
to the usual picking, placement, and transform tools. Play controls sit beside
the mode selector. Outskirt Stand supports one editable terrain patch in
addition to its prepared environment. On a scene without that patch,
**Sculpt** and **Paint** open with an **Open Manage** button. Create or
import a Landscape to enable their brush controls.

**Manage** creates a flat grid or imports a grayscale PNG heightmap. Set sample
spacing, origin, and import relief in metres. A new Landscape starts with
**Material: None** and the same neutral surface used by a Plane. Sculpting and
collision work with this surface. In **Paint**, choose **Sand and Gravel
(sample)**, **Custom two-layer material**, **Custom layered material**, or a
project recipe from **Material**. Choose **None**
to see the neutral preview again. Painted weights stay in the level when the
material changes. Each side accepts 2–129 samples.
**Frame Landscape** centers the view.

**Sculpt** offers Raise, Lower, Smooth, and Flatten. Flatten samples the height
under the first click. **Paint** adjusts the selected target layer's weight.
Drag to add that layer, hold Shift to erase it, or choose **Smooth Weights**
to soften a transition. **Fill Layer** and **Clear Layer** set the selected
layer across the whole Landscape. These commands preserve shape and collision.
Set radius and strength, then drag over the grid. Releasing the button saves
one stroke to the scene history. Escape cancels the current stroke, and Undo
and Redo apply to terrain creation, removal, sculpting, and paint. The authored
height grid drives both the visible mesh and Play collision. The station's
existing terrain meshes remain separate geometry. Place an editable patch in
open space or above the existing ground where the two surfaces overlap.
Manage displays the existing patch's origin and grid. Resolution, spacing
and origin are creation settings. The working scene uses a separate prepared
forecourt material and texture maps.

The **Custom two-layer material** has two target layers. Select a layer, give it a name and
color, and optionally import a color PNG and a grayscale height PNG. The
editor stores 64 × 64 image tiles in the level and repeats them every four
metres. The color field tints an imported color tile. **Weight** blends by
the painted weights. **Height** uses the layer relief to adjust the transition
between them. A custom layer without a height tile has flat relief. Roughness
applies to the whole material.

For reusable surfaces, select **Custom layered material**. **Import Surface**
takes a color image and optional normal, roughness and microblend maps.
Assign a surface to the base before painting additional targets. **Export
Palette** writes a `.phlandscape` file with its layer settings, texture maps
and mip levels. **Import Palette** installs that file in the destination
project’s material library. Select it from **Material** to apply it. The
palette excludes terrain geometry and painted coverage. Keep palettes made
from private maps outside Git.

On **Outskirt Stand (Rebuild)**, choose **Outskirt Terrain** in Landscape Paint.
It supplies eight targets covering loose sand, cracked ground, gravel, sandy
soil, compacted forecourt, and three asphalt surfaces. Paint a selected target
in the viewport. Shift-drag erases its coverage. Weighted ground targets share
coverage, and independent overlays accumulate above the ground in layer order.
Use **Microblend** to include prepared detail in a target's transition.

Change a target's material, name, texture scale, tint, blend, or position in the
list. Its coverage stays attached to its ID. The first target fills the remaining
ground coverage. **Save as Landscape Material** writes a reusable recipe under
`config/landscape-materials`. The level keeps its own painted masks and layer
overrides. New landscapes remain neutral until a material is assigned.

The Outskirt recipe uses a 257 × 257 coverage grid separate from sculpt samples.
The renderer compiles coverage into sparse tiles and uses the original material
mips. Strokes keep immutable surface textures and geometry resident while a new
mask snapshot is prepared. The working scene still uses its prepared station
package for its original textures and masks.

The headless `PhlosionSceneEdit --landscape` query reports the active patch
and revision. A `--landscape-plan` can create a flat patch, assign a
`material_recipe` such as `outskirt-terrain`, and replay the same brush tools
using world X/Z points. Numbered paint targets use `paint-layer-1` onwards.
The base is `paint-base`. Review the proposed result first.
Add `--write` to save through the same layout and collision path as the
viewport. Keep the plan with the scratch scene if the strokes need to be
replayed. Reopen the saved layout and continue painting or sculpting in Qt.

## Placing and inspecting the station

In the Qt Scene view, open **Environment → Outskirt Stand** in the Content Browser to see the
**Station Marker Post** tile. You can also find it by name using search.
Drag it onto the station plan to place it on the quarter-metre grid, or choose
**Add to Scene** to place it near the field approach. The editor selects the new
post. Use the gizmo or Inspector to move it, and use Undo or Redo to review the
change. Drop a post onto an existing Outliner folder or the scene root, or
enter a new path in the Inspector's **Folder** field. The layout file stores
marker positions and any custom `editor_folder` paths.
These decorative posts leave the traversal boundary and collision unchanged.

At the world root, **Forecourt Ground**, **Player Start**, **Sky**, **Sky Light**,
**Sun**, and **Wes** stay visible when the other branches are collapsed. **Characters**
contains **Willie**, **Willie Start**, and **Field approach**. Double-click a
character or start to frame it. In the detailed station, moving **Field approach**
repositions both starts. The Colosseum reference can take them from the opening story.

**Battle** exposes the configured encounter and cast. **Battlefield Layout** shows
the editable arena, its edge guides, and the cast's authored start positions. The
cast appears in the Battle Game preview. **Day and Night** shows the clock, moon,
and fixture emitters. **Weather** includes rain, audio, and the prepared surface-water
basins. The sun, sky, ambient light, and weather rows show values owned by World
Environment. Use a World Environment preset for saved time-of-day and rain overrides.
**Environment** contains collision, world-map boundary handles, and forecourt dressing.
Prepared rocks have one row per placement across their levels of detail. Authored
shrubs inside the station layout appear under **Forecourt Detail / Shrubs**.

Expand **Fuel Station** in the Outliner, then expand **Fuel Canopy** to see
the four original pumps, two concrete islands, and the canopy fixture and
structure branches. Under **Outskirt Stand**, the prepared door assemblies,
signs, storefront frames, porch lights and foundation sit under **Outskirt Stand
Exterior**. Use **Stand Front Door** or **Stand Rear Door** for the moving
parts. For a view inside, select **Market island** under **Interior →
Fixtures → Shop** and press **F**.
**Road** groups the asphalt, markings, shoulders, and ground detail.
Framing a terrain piece shows the section near the stand.
Select **Fuel Pump 2** and press F to frame it
under the canopy. **Reset View** returns to the overhead plan. Choose
**Browse Source Asset** in the Inspector to find the
shared **Outskirt Fuel Pump** in **Environment → Fuel Station**.
The original exterior parts are read-only imports from the prepared Blender
export. Select one to frame it or use **Browse Source Asset** to find its
mesh, materials, and textures in the Content Browser.

Drag **Outskirt Fuel Pump**, **Desert Stone**, or **Desert Scrub** into Scene, or choose
**Add to Scene**. Pump copies live under **Fuel Station → Placed Copies**.
Stone and scrub copies live under **Environment / Forecourt Detail / Placed Dressing**.
For a batch, open **Project Tools** and choose **Preview Forecourt Dressing**.
Set the area's center and dimensions in metres, the target number of copies,
and a seed. The layout overlay highlights proposed placements on clear ground
inside the station boundary, away
from the road, entrance, buildings, and existing props. Reuse the same settings
and saved layout to reproduce the same placement.
Use **Apply Forecourt Dressing** to save the batch under **Environment /
Forecourt Detail / Generated Dressing**, or **Cancel Forecourt Dressing** to discard
it. Each generated actor stays editable. One Undo removes the whole batch.
Each copy has its own snapped X/Z position, can be grouped or duplicated,
and links back to the shared mesh. The editor saves the asset ID and position
under `placed_props` for Scene, Qt Game, and standalone field play.

## Outliner correspondence with the Unreal Outskirt map

The main station follows the Unreal map's exterior landmarks and
[interior inventory](EDITOR_AUTHORING_AUDIT.md#outskirt-stand-interior-and-editor-performance).
The main layout has 637 placed actors. The 630 rows corresponding to
the Unreal interior cover 575 static meshes, 46 lights, four follow
camera zones, four residents and the freezer sound. Three counter rail
lights replace the extra point sources at the bar bulbs. Each pendant
has one spotlight. Phlosion adds a local exposure volume, a glass mesh
under **Architecture → Storefront glazing** and a glass child on each
of the three display freezers. Both hinged doors sit directly under
**Outskirt Stand**. See the
[room guide](OUTSKIRT_INTERIOR.md#main-station) for a walk-through.

The Outliner nests 579 attached actors under their supports. Source
folder paths remain in the layout as a fallback. The entry mat is under
Architecture. Expand **Fixtures → Shop → Market island** for its 114 items.
These links include lights and seated residents, each rail with its
counter, the storefront panes and each freezer's glazing.
Many meshes are independent roots.

To stagger the idle animations of two residents, select one resident and
set **Animation → Idle offset (s)**. For example, try 0.35 seconds on
one copy and leave the other at zero. The preview samples the looping
clip that much further ahead. This changes only the selected placement.
Its dialogue, facing and other copies of the same preset stay as they
were. Set the offset to zero to restore the original timing.

Right-click an item and choose **Select Parent** to find its shelf.
**Select Attached Objects** selects descendants without the shelf. Clear
the filter to include the whole branch. For a new row, select its items,
choose **Edit Attachments**, search for the shelf by name or ID, and
click **Attach**. Check the **Edit** rows first. A nested selection keeps
its internal links. **Detach** frees only the top selected objects.
Neither command snaps the objects. Use **Check Placement** separately.

To change one property across several placed actors, select them together
and open **Edit Shared Properties** in the Inspector or Outliner context
menu. For example, select both stand doors and choose **Hinge / Open on
approach**. Switch it off, preview, and save once to change both doors.
For mixed dimensions, use **Add** or **Scale to (%)** to keep the original
differences or proportions. Read the list of attached objects before
saving a rotation or scale. Selecting both display freezers 1 and 2 and
turning them by one degree also moves 264 descendants. Cancel a preview
to keep the saved layout. Use **Material Tint** to change a shared color.

Before moving a loaded shelf, open **Translate Selected Objects** and enter
an offset. Check **Also affected** for the attached stock. The same list
appears on arrangement and snap previews when more objects will move.
If a link would move a selected anchor, edit the row separately or detach
the anchor. A saved transform plan also checks indirect moves when reviewed.

The optional `attached_to` field references a static mesh by stable ID.
Transforms are stored in world space. Moving or turning a parent updates
its descendants. Selecting a child directly adjusts its placement. A batch
that includes a parent and a child applies each explicit transform once.
Moving a child to a folder detaches it. Removing a parent keeps its children
in place. Undo restores the links. Repeat remaps links between objects
copied together. Repeating a parent alone copies only that selection.
Arbitrary Unreal material and component graphs remain outside this format.
The exterior shell remains a prepared assembly. The Colosseum reference retains its own cutaway room,
resident cast and sequence cameras.

The Unreal map has an independently placed sky, sun, sky light, moon and exposure
volume. Phlosion supplies sky, directional light, ambient light and exposure from
its World Environment. Point and area emitter rows report the real station profile.
An individual authored station light or camera placed in Scene remains editable
through the layout. A prepared station part or runtime-system row supports
inspection. The Tree menu lets you collapse the scene to its landmarks.

### Inspector correspondence

The Qt Inspector shows the selected actor's type, grouped properties, transform
and source where each applies. Source identifies baked or gameplay-owned data
and links catalogued assets. Controls on placed cameras, lights and weather
presets save through the station layout and use its undo history.

| Outliner family | Details in the Unreal Outskirt map | Inspector in Phlosion |
| --- | --- | --- |
| Player Start, Wes, Willie | Spawn capsule and facing. Character mesh, movement and camera components. | Move Player Start in X/Z or edit its yaw in Spawn. The change applies in Game and standalone play. Field approach still moves both starts together. Wes has component sections for his mesh, animation, capsule, movement, spring arm, follow camera, input and interaction. Willie shows his encounter interaction radius. |
| Forecourt, road, station meshes and doors | Mesh, materials and collision. Hinged doors have interaction, automatic movement and swing audio components. | Prepared parts expose source and bounds. Stand Front Door and Stand Rear Door expose hinges, automatic triggers and audio. The recovered interior uses a separate traversal trigger. |
| Cameras | The four interior camera zones have trigger bounds, offsets, boom and angle settings. The Battle Manager owns a camera component. | Placed cameras expose editable field of view, yaw and pitch, plus live viewing. Recovered story shots report the saved field of view and angle. |
| Lights | Point, spot and rectangular components have distinct source settings. Sun and Moonlight have directional components. | Placed area lights edit intensity, range, source dimensions and color. Profile emitters show their configured dimensions and output. World-driven lights show computed direction and radiance. |
| Sky, exposure, day and night | Sky Atmosphere, Sky Light, post-process volume, and the map's day/night Blueprint have separate settings. | Atmosphere, ambient light and exposure report the active World Environment. Day and Night edits saved time and cycling when a World Environment override is active. |
| Rain, puddles and ambient sound | Outdoor Rain has Niagara, three audio components and an interior audio zone. AmbientSound actors also have their own clips and attenuation. | Outdoor Rain edits saved rain and mist when a World Environment override is active. Without an override it reports runtime values. Puddle basins and weather audio expose their own details. |
| Collision and triggers | Collision profiles and trigger components are attached to scene actors such as the doors and interior camera zones. | Encounter boxes show their shape, dimensions, pitch and trigger status. The scene owns these values. |
| Battle, markers and residents | A Battle Manager owns the field, camera and trainer anchors. Cast and dialogue characters have their own components. | The battle controller shows cast count. Frame a cast row to see its starting position, and inspect facing and model scale. Cast positions and markers follow Battle arena. Recovered residents report interaction radius. |

Select **Wes** in the Outliner and use the component picker in the Inspector.
His native **Wes Player Character** instance corresponds to the Unreal map's
**BP_Wes**. **Browse Source Asset** opens the actual field gameplay mesh and
its clips, and **View Through Camera** previews his third-person lens.
Select Wes or Willie in the Outliner to tune their active components.
**Open Wes Prefab Defaults** or **Open Willie Prefab Defaults** edits the
shared definitions in `config/characters`. **Back to Placed Actor** returns
to scene instance editing. Instance overrides take precedence over shared
defaults. **Reset Instance Overrides** restores the prefab values, and scene
Undo restores the overrides. Wes's Player Start and Willie's spawn still
belong to the scene. The Inspector's numeric changes are read by Scene, Game
and the standalone runtime. Mesh and animation sources are shown on the placed
actor. Willie's mesh and idle animation bindings are in his prefab file.

The **BP_Wes / Placed Actor** section uses the Level Editor Details capture
of the actor in Outskirt Stand. The same picker also exposes the component
Details views and class defaults. The captured catalog contains 2,020
property rows and 277 generated custom rows across ten views, including
advanced properties and nested controls. Use **Filter properties** to find a
label or property path. Controls mapped to Phlosion settings show the current
game value in Phlosion units. Rows marked **Unreal reference** show the
captured design data. The catalog records Unreal features such as
replication, animation Blueprint bindings, collision-response presets and
rendering overrides for comparison.

The Windows taskbar picker opens the built editor and game adapter. Run
**tools/Launch-Editor.ps1** to build from source on a development host.

## Placeable actors and actor prefabs

Use the left **Place Actors** dock to browse and place actor classes. **View → Panels**
reopens it after closing. The dock is accessible alongside Landscape tools while
**Landscape Mode** is active.
Search any class, click its star to keep it in **Favorites**, or use **Recent** to place a class again.
Drag a row into Scene to position it, or double-click for its default placement.
Each category has an icon. **All Classes** lists all available entries, and search
includes names and categories across the dock.

New objects appear at the scene root. In the Outliner, right-click an object
and choose **Move to Folder** to enter a path, or **Move to Scene Root** to
clear it. A path such as `Set dressing/Exterior` creates the corresponding
branches when you move an object into it. Select an editable object or group
and press **Delete**, or use the row menu. One Undo restores the entire
deletion, including Landscape edits and folder assignments.

- **Basic** offers Player Start, triggers, Character, and Pawn. Character and
  Pawn use the prepared Wes or Willie models with editable capsule and facing.
  Set **Use as player on Play** on a Wes-model Pawn to start with its movement
  settings. The scene accepts one active player Pawn.
- **Shapes** places resizable cube, sphere, cylinder, cone, and plane meshes.
  Their collision uses the same geometry as the visible mesh.
- **Lights** offers point, spot, and rectangular sources. A placed Directional
  Light overrides the environment sun, and a Sky Light overrides its ambient
  illumination. Point and spot lights share the renderer's local light slots.
- **Cine** offers Scene Camera, Camera Zone, Camera Target, Rail Camera, and
  Camera Rail End. In **Actor Links**, set a Camera Zone's target to the camera,
  and set the camera's optional aim target. Set a Rail Camera's endpoint and
  travel time to move along the rail while the player is inside the zone.
- **Volumes** offers box and sphere triggers, Audio Volume, Post Process Volume
  (local exposure), and Local Fog Volume. The audio and exposure volumes resolve
  independently by priority. Fog joins the existing volumetric rendering pass.
- **All Classes** also lists Ambient Sound, prepared Wes and Willie templates,
  and project-saved actor prefabs. Search by name from any category and use the
  Content Browser to place prop meshes and other asset-backed content.
Use the dock to add an exterior door, trigger,
target or spawn marker, environment volume, or sound or steam emitter.
Drag prepared exterior meshes and saved actor prefabs from **Project Content**. Select a placed actor to
edit collision, material tint, trigger dimensions, hinge swing, emission or
other applicable component values. **Edit Actor Links** assigns the mesh,
opaque material override, trigger action and compatible scene target, or an
emitter's sound and effect. Trigger actions can fire on entry or exit.
Choose **Save Actor as Prefab** with one or several component actors selected.
The saved asset appears in **Project Content → Prefabs**. The supplied
Outskirt Hinged Door prefab is in **Environment → Outskirt Stand**. Group instances retain
relative placement, and trigger links within the saved group point to the new
copies. Scene-level edits support Undo and Redo.

Doors animate and move their collision in play. Their automatic setting opens
them when the player enters the trigger. A manual door uses Interact.
New **Exterior Door** actors and **Outskirt Hinged Door** prefabs use a
trigger **Half depth** of 2.7 m and a **Swing duration** of 0.32 s. This
gives the default 5.5 m/s pawn time to run through from either side. To
update an existing instance, set both values in the Inspector. Test both
directions with the door fully closed between attempts, especially after
changing pawn speed, the doorway width or the swing angle.

If a closed door forces the follow camera inside the pawn, add a
**Camera Zone** on the approach. Aim a **Scene Camera** at a
**Camera Target** by the doorway, then link the zone to that camera.
Test that backing out of the zone restores the follow view.

Trigger volumes can start an encounter, switch to an authored camera while
occupied, toggle a door, or activate an emitter. Resize trigger and environment
volumes with the Scale gizmo. Turn on the scene overlay to see their bounds
and each marker's facing. Player and NPC Start markers
set the exterior spawn and facing when the opening story is inactive.
Battle Marker slots follow the battle cast order. Environment volumes apply
exposure compensation and an ambient sound gain, with higher priority
winning where volumes overlap. Sound and steam can be enabled independently.

## Cameras, lights, and weather

In **Place Actors**, choose **Cine → Scene Camera** or a template under
**Lights**. The placed
actor has its own Outliner entry and Inspector values. Camera position, yaw,
pitch, and field of view define the review shot. Select the actor and use
**View Through Camera** to see that shot. **Stop Viewing Camera** resumes
the ordinary Scene view.

Area Lights use the same rectangular lighting path as the station fixtures.
Use the viewport transform or Inspector to adjust placement, rotation,
intensity, range, source size, and color.

To tune a whole fixture, select **Display freezer 1** in the Outliner
and choose **Edit → Fixture Lights**. The cabinet links to eight lights
through its strips. Search to narrow the selection. Only checked rows that
pass the filter change. To browse all scene lights, clear **Selected
fixtures only**.

- Set intensity and range as percentages of each light's saved values.
  A 60% intensity keeps the existing balance between brighter and dimmer
  sources. To give them one color, pick a swatch, enter linear RGB, or
  double-click a light's RGB cell to copy it.
- Compare **Adjusted lights**, **Saved lights** and **Checked lights off**.
  Switching the lights off here is temporary. It isolates their effect
  without hiding the meshes. Return to **Adjusted lights** and choose
  **Save Lights** to commit the change as one undo step.
- **Select Lights** and **Select Emitters** discard the preview. Use the
  first to inspect the light actors and the second to find their immediate
  parents, such as the cabinet strips.

Use **Environment → Weather Presets** to set the scene's **World Environment**
actor. Applying another preset updates that same actor. Edit starting time,
rain strength, mist, and the day/night cycle in the Inspector. A saved preset
sets the weather when the scene enters Game or standalone play.

Camera, light, and weather edits are stored in `scene_actors` in the station
layout and use the same Undo and Redo history as the other station objects.

Browse **Environment** and apply a material or texture filter to inspect
the prepared exterior's surfaces. Search also matches the parts that use them.
Cooked character packages publish material slots and referenced textures in
their Pokemon folders. Shared maps have one browser entry.
Open **Asset Parts** on a model, select a material
or texture, and click **Browse Asset** to open its folder at that entry.
Double-click a texture or material to inspect the image and source details.

The optional **Rain comparisons** review group adds fourteen setups of the same detailed station.
`config/scenes/rain_comparisons.json` supplies their visual/audio sources, initial
intensity and sweep selection; the generated review descriptor supplies scene-picker entries.
The launcher aliases the existing station paths in its private location catalog.
No geometry is copied. Comparisons use 22:00/overcast (the dry Hybrid review cycles
daylight instead) and own an independent
0–1 rain control, exposed as a draggable Game overlay with an automatic three-minute
sweep. The named light/medium/heavy scenes are starting values, not discrete states.
The rain source is captured by field and battle presentation instances and by the
replacement weather audio owner. Returning to an ordinary scene restores launcher
defaults. A replacement is constructed before replacing the current session, and
no process environment variables are changed by scene selection.

The detailed export's `.phlosion/outskirt-station/v1/encounter.json` supplies its
spawn, collision and camera data, generated from the accepted assembly.
For the reference, `config/scenes/outskirt_overworld_preview.json` owns Wes's outdoor spawn,
Willie's provisional outdoor spawn and facing, the interaction radius, the
four recovered environment nodes used for collision, the authored train
blockers and approach sensor, and exploration camera framing. Its v4 schema
makes these choices game data instead of engine-fixture constants. The
editor begins outdoors. Wes uses the existing collision and animated movement
controller; Willie idles in the recovered model. Pressing E/A inside the radius
enters the battle scene. Completion, skip, or cancel returns to the same outdoor
position; Stop/Play resets to Wes's starting position. Willie's exact original
outdoor spawn has not been recovered, so this placement is authored for testing.
The M2 replay checks the recovered ramp lip and slope, blocker, keyboard
movement, mouse and controller camera orbit, and synthetic focus/reconnect on
the enrolled renderers. The visible D3D12 editor checks qualified physical
detach/reconnect, focus recovery, and the Pause/Play, Stop/Play, and Scene/Game
transitions; the game test plan records the trace and replay evidence.

`config/scenes/outskirt_battle_preview.json` owns the temporary starting lineup:
Wes behind Umbreon and Espeon, opposite Rider Willie behind Zigzagoon and
Poochyena. Umbreon, Espeon, and Poochyena render from the same cooked PHLOs
and material path used by the Character Prefab inspector, including native
material composition and mesh visibility. The temporary fixture calls the
shared runtime model provider to place these actors in its open battle pass.
That provider uses the engine model instance with the optional Pokemon profile.
The six transforms in the cast file follow the live Willie battle's
double-battle grid at the recovered field origin. Its roster-dependent distance factor is
0.875. The importer maps one GameCube unit to 0.10 engine units: Wes stands
at X=-5.6875, his Pokémon at X=-3.5, Willie at X=+5.6875, and his Pokémon
at X=+3.5. Umbreon/Espeon occupy Z=-2.625/+2.625;
Zigzagoon/Poochyena occupy Z=+2.625/-2.625. The two
sides face +X and -X. These use the recovered generic grid layout and slot
order on the Outskirt battle field; the original encounter's distance class
and camera animation are now measured from a copied Willie battle state. See the
cast research (external `PokemonGCAssetResearch/docs/colosseum/BATTLE_CAST.md`)
for the source evidence.

The Colosseum reference uses this grid directly. At the
main Outskirt station, the game
maps the grid to [−Z, X] around the arena center. Wes faces +Z from the
fuel station side. The editor guides, battle cameras and effects follow
that placement. Rebuild uses its own world-space markers.

The scene stores source camera height/span separately from render-model size.
Its Umbreon and Espeon `camera_target_offset` values are measured mean
retail focus points relative to their grid roots; the replacement models do
not carry the original Colosseum target-part IDs.
The scene's `ally-left/right` and `opponent-left/right` IDs are legacy slot
names in the fixture; they now identify first/second Pokémon rather than
screen-left/screen-right positions.
The fixture's cast wide shot aims lower toward the arena so Espeon and
Zigzagoon stay above the lower HUD panels at both supported aspect ratios.
During battle, WASD flies the camera,
Q/E moves down/up, holding the right mouse button looks around, Shift moves
faster, the wheel moves forward/back, and R restores the scripted starting shot.
Camera inspection works while the battle is stopped or paused.
Zigzagoon has no Scarlet/Violet model; it, Wes, and Willie still use recovered
Colosseum GLBs under `D:/ProjectData/Games/PokemonCyberpunk/BattlePreview`.
Zigzagoon's recovered fur still looks sparse in the battle close-up, even when
its mesh is baked without animation. Replacing or repairing that source asset
remains separate from the Scarlet/Violet material-path fix.
See `PokemonGCAssetResearch/docs/colosseum/BATTLE_CAST.md` for the GC sources.

Regular and shiny Espeon, Umbreon, Poochyena, and Mightyena PHLOs reside in the
game mount. An ignored `content/autochess` junction adds 570 prefabs from the
shared private catalog. The editor routes Character Prefab inspection through
`PokemonModelPreviewPlugin`; battle actors use the separate runtime-only
`PokemonModelRuntime`. Both delegate generic presentation to the engine. See
[Pokemon models](POKEMON_MODELS.md) for the package and verification boundary.

Future authored locations should have stable game scene IDs, cooked environment
assets under `content/phlosion`, and game-owned editor/runtime implementations.
Battle scenarios should be starting setups within a location, rather than
separate copies of its environment. The current game-owned preview can evolve
into authored scene and runtime implementations.

The [Colosseum reference interior](OUTSKIRT_INTERIOR.md#colosseum-reference) is a separate location within the field session.
It owns separate collision, a recovered fixed camera and resident cast, retaining
party, inventory and opening progress. Its private package is enabled by the
normal launcher. The diffuse/cutaway material is a game shader hook composed
with the Pokemon character material package.

The third rain comparison family, `rain/hybrid-light`, `rain/hybrid-medium`,
`rain/hybrid-heavy` and `rain/hybrid-sweep`, uses CP2077 v4 falling rain and
CP audio with selective surface impacts. Sand/default materials keep CP small
splashes; named hard materials and pooled water use restrained spatial impacts
and water rings. Its single-crest/droplet masks replace repeated full-burst art.
Impact spray, independent mist and impact glow are disabled. Puddles/wetness are
shared with both original families. The hybrid alone offsets rain presentation
by 60 seconds to avoid the recovered motion formula's initial phase convergence;
world, wetness, gameplay and audio clocks retain their normal start.
Settings and exact material rules are in `config/environment/rain_hybrid_experiment.json`.
The normal project starts in `fixture/scene` (Outskirt Stand) with Hybrid visuals
and CP audio. Daylight cycles every 120 seconds from noon; weather independently
sweeps from dry to full rain in 90 seconds and back to dry in the next 90 seconds.
Pause/focus loss freezes both clocks; Stop/Play restores noon and dry weather.
Explicit launcher lighting/weather options override these defaults. Use
`-WeatherPreset clear` to hold rain off while retaining the daylight cycle.

The normal picker has three scenes. Rain comparisons use a separate descriptor.
`Launch-Rain-Comparisons.ps1` or explicit `Launch-Editor.ps1 -RainComparison <id>`
generates the ignored `phlosion.rain-review.project.json` with the fourteen old
comparison entries. Their slider/Auto sweep controls and source isolation remain
available for regression review. `rain/hybrid-dry` retains its dry 120-second
daylight cycle; the other comparisons retain their fixed 22:00 lighting.

## Character review

**Characters → Wes → Wes Gameplay Mesh** shows the field model loaded by
the active presentation. In **Asset Parts**, check the source, material
properties and available detail groups. The recovered Colosseum library
entry and the battle cast have separate bindings.

The picker, Play and standalone review use the private [wes-v004 publication](ENVIRONMENT_ASSETS.md)
for **Outskirt Stand**. The field and allied trainer share one model, 85
skinned detail groups and a hair profile. Coat cloth runs in the field.
The model’s clip order is **Run, Idle, Anim22, Walk**. Locomotion resolves
unique names. The send-out uses Anim22, the right hand socket and WesHead
for camera targeting.

The launcher supplies `PHLOSION_OUTSKIRT_STATION_WES_ROOT` alongside the
recovered inputs. The active layout selects the character each time a scene
loads. **Outskirt Stand (Colosseum reference)** retains its own field player,
trainer, opening and interior. **Rebuild** has no default pawn. A Wes pawn
placed there uses the station model.

For a field experiment set `PHLOSION_OUTSKIRT_WES_GLB` and
`PHLOSION_OUTSKIRT_WES_LOD_JSON` together. Supply matching
`PHLOSION_OUTSKIRT_WES_CLOTH_JSON` and `PHLOSION_OUTSKIRT_WES_HAIR_WIND_JSON`
as needed. An explicit field override leaves the trainer alone. A custom
battle cast can supply its own model with both `hair_motion_profile` and
`character_lod_profile` relative to its cast root. Keep these inputs private.

The station's `phlosion-gltf-lod-v1` file uses a 2.5 m distance to
WesHead with an 8% band. For an experiment on a separate copy, add
an optional `reference_view` beside `groups` in the profile.

```json
{ "reference_view": { "height_px": 1080, "vertical_fov_degrees": 45 } }
```

Every group then needs a named anchor. The field, trainer and Asset
Parts preview use the [projected size](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/GLTF_SCENE_ASSETS.md#skinned-detail-selection)
to adjust the switch for the current camera and render height.
Asset Parts shows the reference focal length in pixels. Leave the
field out to keep the existing distance switch.

The [character rendering roadmap](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/CHARACTER_RENDERING_ROADMAP.md)
records the earlier trials and remaining release checks.

## Renderer enrollment

The ordered `rendering` lists in `phlosion.project.json` govern editor/runtime
selection. Windows uses D3D12, then Vulkan; Linux targets Vulkan. OpenGL is
shelved and excluded from both games even when the engine legacy build is enabled.
Native Linux validation remains separate from Windows Vulkan qualification.
