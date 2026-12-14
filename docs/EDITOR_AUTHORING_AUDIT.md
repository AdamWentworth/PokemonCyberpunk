# Pokémon Cyberpunk manual authoring audit

**Current focus.** The [main station](OUTSKIRT_INTERIOR.md#main-station) now
contains the furnished room. Use it to check selection, asset reuse, editing
and Play performance. The 142-actor Rebuild trial below is a historical
measurement of a smaller room. See [manual authoring priorities](#manual-authoring-priorities).

**5 December 2026.** Phlosion can manually author parts of the current game. Recreating the whole playable slice still requires prepared assets, external data and game code. The detailed Outskirt Stand already demonstrates foliage painting, editable terrain, blockout, prop placement, character tuning and the runtime that consumes those edits. Much of the existing station comes from a Blender assembly, and much of the game design lives in project files.

**11 December update.** The [Rebuild scene](EDITOR_SCENE_MODEL.md#landscape)
is the place to test creation from an empty grid. Landscape Paint now supports
project recipes, reusable surface palettes and the eight-target Outskirt
Terrain recipe. The coverage matrix below records the
December 5 review.

## Import and placement on 12 December

The [first prop trial](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/ROADMAP.md#first-task)
passed for a textured static model on the development PC. With engine `0a290d4`,
the imported marker was previewable and could not be placed. Engine
`8cc9e80` and the game changes in `480c1ac` connected the Content Browser,
station actor, field renderer and review exporter. See the
[workflow](EDITOR_SCENE_MODEL.md#place-an-imported-static-mesh) and
[repeatable checks](TEST_PLAN.md#static-import-through-export).

- **Fixture.** The disposable project started with empty Rebuild and empty
  content mounts. Forge published an original survey marker with 80
  triangles, one material and one texture. We supplied a floor and
  possessed player in the fixture layout. Both real saved layouts kept
  their original hashes.
- **Place and reopen.** Two hidden Qt launches placed the same project
  asset, one on D3D12 and one on Vulkan. Each undid and redid the
  placement, then moved the new instance. Reopening showed separate
  object IDs at X −0.81 and +0.81 metres with one shared mesh path.
  SceneEdit rejected both stale plans. The Colosseum reference did not
  offer placement.
- **Revise.** A texture-only update kept the asset ID, root path,
  material slot ID and both transforms. The two blue markers turned
  orange in Scene and Play on both APIs at 1280 × 720. Two clean cooks
  matched across all six files. The versioned reimport used identical
  child payloads. Stale source and cooked hashes and a missing source
  texture left the prior publication intact.
- **Relocate.** A review built with the saved layout contained the
  revised root, four current resources and one texture. It ran after
  relocation on both APIs with the same layout and both orange markers.
  The game test reopened after a command-line reimport. The engine's
  `PhlosionQtStaticModelImport` test exercised the Qt reimport dialog and
  refreshed an in-memory snapshot. Live replacement of a moving or
  skinned character is separate work.

With the pinned build, a separate Qt run on each API switched through
station, reference, Rebuild, station, Rebuild and station. Each visit
restored the same import identities and two live resource scopes with
zero allocation failures. The station used V004. The reference kept
its own player. Empty Rebuild shared palette resources but had no
placed actors, interior or story. Both real layout hashes stayed fixed.

## Rebuild doorway

**12 December 2026 on the development PC.** The first room trial
started with an empty Rebuild copy. Project prefab files supplied the
room kit. SceneEdit placed two bays, a player and lighting group, the
stock hinged door and the imported marker. Qt applied 35 transforms
as one edit, undid and redid it. All positions survived reopening.
A stale placement and a stale Inspector edit left the saved file
unchanged. The original reference, station and Rebuild stayed intact.

### Running through the door

A sprint through the original door opened it on approach. On the return
the leaf pushed the pawn 1.015 m sideways and the camera distance reached
zero. Increasing trigger half depth from 1.9 to 2.7 m and shortening the
swing from 0.60 to 0.32 seconds cleared the path. Both
[placement defaults](EDITOR_SCENE_MODEL.md#placeable-actors-and-actor-prefabs)
now use these values. The regression test failed on the old defaults
and passed with the new ones.

- The 5.5 m/s pawn started at Z +3.2 m, stopped at the end walls at
  Z ±5.475 m and completed three round trips. Each run recorded six
  entries, six exits and 32 colliders. The pawn stayed grounded at the
  threshold, with up to 11 mm of vertical movement at the floor joint.
  The minimum camera distance was 1.16 m.
- Qt Play and the relocated standalone review ran on D3D12 and Vulkan at
  1280 × 720. With Qt input events one frame later to align simulation,
  all four runs matched for 866 ticks in position, velocity, movement
  input, facing, door angle, overlap counts and camera position, pivot
  and distance. The reimported marker changed from blue to orange.
  Stale hashes and a missing source texture preserved the last good cook.
- Snapshots at the first far wall and after the third return came from
  separate runs. Both showed seven resident entries, 633,125,572 bytes
  and no loading failures. In the aligned runs, the first recorded tick
  appeared 5.0–8.6 seconds after launch, sampled every 100 ms. Standalone
  process private memory at each return was 2,756 / 2,756 / 2,758 MiB
  on D3D12 and 2,626 / 2,625 / 2,624 MiB on Vulkan.
- A longer standalone replay matched across APIs for 2,820 ticks and
  ten round trips. From the first return to the tenth, private memory
  changed by +1.57 MiB on D3D12 and -2.51 MiB on Vulkan. Neither run
  grew steadily. The final snapshots still had seven resident entries.
  This exercises a loaded scene. Cross-location lifetimes remain untested.

### Reusing the kit and linking locations

A second empty project copy used the same bay and group files. Qt
placed the centreline at X 9 m and the pawn at Z −3.2 m. This time the
door came straight from the updated prefab. With automatic opening
disabled the player stopped 0.465 m from the hinge plane. Re-enabling
it restored the saved layout. The second export and Play again matched
on both APIs for all 866 ticks. Across the two aligned sets this covers
48 doorway crossings. Both exports include the revised marker and
the V004 player. On the development PC, open `Play Outskirt Stand.cmd` in
`Room Review` or `Annex Review` under
`.phlosion/agent-work/station-followup-20261212`. These are local
test builds. Both launchers also started at their default 960 × 540
with no shader path override. The launch checks used dummy audio.

**Closed-door camera.** In the manual-door control run the obstructed
follow camera came within 0.145 m of its pivot and showed the inside of
the character. A separate copy used a Camera Zone on the approach, a
Scene Camera to the side and a Camera Target at the entrance. In Play
on each API, the shot showed the player against the closed door and
backing out of the zone restored the follow camera. This is a local
authoring workaround. The general close-obstruction case remains open.

**Deferred gameplay work.** A door action toggles an actor in the current
layout. The recovered interior has a separate game-specific route. If a
future design calls for travel between authored scenes, test arrival,
return, failed loads and resource lifetime then. The current interior
work can proceed in one scene.

## What a designer can create today

Starting from the detailed station, a designer can place prepared mesh copies, use a seed to scatter rocks and shrubs, paint additional foliage, block out solid structures, build a small collidable Landscape, paint two-layer or project materials and add surface wear. They can place lights, cameras, target and spawn markers, linked doors, triggers and sound/effect actors. They can place a prefab, adjust supported instance fields, save supported groups as new prefabs, and tune Wes's movement and camera.

Export a supported glTF or GLB from Blender and import it into the
fixture mount. The station and Rebuild can place its cooked static mesh.
Reimport a changed source under the same ID and verify every placed copy.
[Engine static importer](https://github.com/AdamWentworth/PhlosionEngine/blob/main/src/engine/editor/StaticModelImport.cpp) · [Game placement adapter](../src/editor/CyberpunkEditorPlugin.cpp)

| Current game content | What is editable in Phlosion | What still requires work outside the editor |
| --- | --- | --- |
| Stand interior and shelf stock | Pick through glass, space stock by mesh edges, inspect shelf support, link stock to the fixture, adjust common fields and restore imported materials. Undo a batch. | The source mesh defines slot boundaries and UVs. An assignment needs a compatible published surface. Stock LOD rules remain game-specific. |
| Station, pumps, canopy, road and ground | Inspect and frame originals. Place supported copies. Add blockout, foliage and paint. | Original placements, groups, source meshes, the road surface and collision come from the prepared export. A Landscape patch is an additional surface. |
| Wes and Willie | Spawn controls, Wes movement/capsule/spring arm/follow camera and supported shared prefab values. | Source mesh, clip and input bindings have inspection or source-file workflows. Importing a new rig and making it a playable character needs a stronger pipeline. |
| Sky, lights, rain and puddles | Place lights and fog volumes, isolate fixture lights, change brightness, range and color together, and preview time and weather. | Fixture definitions, lighting bake, rainfall behavior, shelter rules, puddle shapes, wetness response and weather mix are prepared data or code. |
| Willie battle | Arena and spawn/slot markers, live battle review and VFX/sound previews. | The four-member roster, movesets, stats, targeting, opponent decisions and resolution use JSON/C++. Shots, reactions and effects have separate code/data bindings. |
| Field menus, inventory, PDA, map and battle HUD | Exercise screens in Play, including the animated model in party Summary. | There is no visual authoring workflow for these screens, their controller focus, data bindings and transitions. The implementation draws prepared UI art with game code. |
| Colosseum reference opening and interior | Review the separate location, inspect registered residents and shots, and play the room and departure. | Recovered room, resident and vehicle assets, portal, camera, dialogue, visibility, motion keys and attachment bindings live in prepared data and code. |
| Game audio and battle effects | Audition known sounds, preview existing effects with audio and configure supported placed emitters. | Creating a new emitter graph or audio event, timing it to motion, and routing its parameters through combat or weather still uses external files or C++. |

[Editor workflows](EDITOR_SCENE_MODEL.md) · [Prepared environment](ENVIRONMENT_ASSETS.md) · [Field menus](FIELD_MENUS.md) · [Reference opening](NARRATIVE.md)

## How to use the matrix

Start with **Authoring matrix** and filter by area, scope or coverage. **Native** means the identified structure or value can be authored and saved in the editor. **Partial** identifies a workflow with remaining source work. **Import** covers an external hand-authored source accepted by an editor importer. **Prepared** covers existing art or data that can be inspected, previewed or selectively placed. **Config** and **Code** identify the source changes needed to author the current result.

**Scene objects** lists every the development PC Outliner object returned for both registered locations. Its transform and field counts distinguish source inspection from editing. **Inspector fields** lists the native fields actually returned, with their current values and editable flags. Wes's captured Unreal fields are accounted for in the object inventory as comparison rows. They do not add independent Phlosion parameters.

**Catalog** records each discovered asset ID across the two locations, including project and library content. Its usage flag shows what the editor reports. Related package assets, casts and UI/audio dependencies are recorded in **Prepared GLBs**, **Package files**, **Effect and UI files** and **Runtime bindings**. **Source parameters** tracks source-file property paths. **Battle moves** records each configured move slot and the runtime Struggle fallback.

The inventory includes the default playable station, its registered Colosseum reference, and explicitly labeled tools, fallback assets and review inputs. It records published payloads and procedural systems through their asset IDs, manifests or recipes. The source and editor audits do not establish the historical authorship of every concept, texture or model. They establish where equivalent work can be done by hand.

The workbook covers **121 workflows**, **259 default scene objects**, **42 reference scene objects**, and **8,186 catalog IDs**. Sixteen workflows qualify as Native at the scope of their individual rows, and 27 qualify as Partial. Nine of the default objects expose a direct position edit, and 11 expose a direct transform or native inspector edit. The default catalog marks 142 assets as used in scene and 44 as placeable. Those counts measure different things. For example, a new pump can be placed from the catalog while the four original pump positions come from the assembly.

The Wes instance exposes **25 editable native fields out of 43 native rows**. The same inspector response includes 2,297 Unreal comparison rows. This is a concrete case where the audit distinguishes controls, read-only source bindings and reference material. The source-parameters tab contains 19,453 entries, including prepared fixtures, material data and battle programs. Use those entries to identify specific properties to surface as each tool is implemented.

## Manual authoring priorities

### Outskirt Stand interior and editor performance

Use the [Unreal layout](EDITOR_SCENE_MODEL.md#outliner-correspondence-with-the-unreal-outskirt-map)
to exercise the [editor roadmap](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/ROADMAP.md#next-task).
Use a copy of the main layout for destructive tests. Keep the Colosseum
reference intact and use a separate project copy for [Rebuild trials](TEST_PLAN.md#stock-a-shelf-and-measure-play).

#### What the reference contains

The 12 December inventory used a copy of
`PokemonCyberpunkUnreal/Content/Maps/OutskirtStand.umap` after the
7 December layout change (`d742ba2`). The map has 698 actors. Under
**Outskirt Stand / Interior**, 630 actors comprise 575 static meshes,
38 rectangular lights, five spotlights, three point lights, four camera
zones, four dialogue characters and one ambient sound.

The market island measures 3.02 m long, 0.98 m deep and 1.525 m high.
Its 114 items use three meshes. The Antidote mesh appears 78 times with
five finishes for Antidote, Awakening, Burn Heal, Ice Heal and Paralyze
Heal. Potion and Super Potion each appear 18 times. In total, 56 items
have a tilt. For this trial we converted centimetres to metres,
mapped Unreal XYZ to Phlosion XZY, and accounted for bottom-centre
pivots. We checked the resulting orientations against the source transforms.

#### What belongs in the editor

Use the Unreal room to check whether a designer can find and change the
same things in Phlosion. Count the decisions they can actually make.

| Designer decision | Expose | Keep internal |
| --- | --- | --- |
| Move a cooler or an entire shelf | One selectable fixture, attached items, physical dimensions, pivot, snap, independent placement and collision | Draw grouping, culling cells and collision acceleration structures |
| Change the look of stock | Mesh path, source material slots, shared users, individual overrides and reset | GPU bindings, generated texture mips and shadow passes |
| Light the cooler | The fixture and its actual emitting parts, color, brightness, size, direction and falloff | Light clustering, atlas allocation and generated bounce data |
| Populate a street | Reusable character and prop definitions, placements, visible cost by distance, gameplay overrides | Streaming, skinning buffers and detail selection per pass |

These are design targets. The current tool surface and its gaps are
[listed above](#what-a-designer-can-create-today). Prefer a separate Outliner
object when something needs its own selection, movement, visibility or
gameplay. Keep dependent properties on the owner. Make a shared resource
when a designer needs to update several objects together.

For future assisted edits, start with a proposed list of stable object IDs
and before/after values. Show the linked objects and let the designer adjust
the scope. Recheck source revisions and selection before applying the same
validated command used by the Inspector. One approval should produce one
undo step. This workflow can be exercised manually without a model.

#### Shared color trial, 13 December

In a copy of the main station, the Qt Inspector selected 18 Super Potions
and linked their tint. Changing the group, making an exception, undo, redo,
reopening and Play worked on both D3D12 and Vulkan. The station itself
retains its original colors. View the measurements and limits.
The slot trial
extends that workflow to one material at a time. Tints use numeric slots.

#### Shelf placement and material assignment, 13 December

In a disposable main station, Qt arranged 18 items,
repeated a measured interval and lowered a group onto a shelf. A designer
can now [assign a map or material](EDITOR_SCENE_MODEL.md#borrow-a-material-or-a-texture)
without editing the original. The assignment records the shape and UVs
of both slots. In a separate reimport trial the picker marked a changed
source slot inactive. Reassign or restore it after review.

#### What worked in Qt on 12 December

- A script assembled the reference placements. In a separate test starting
  with an empty shelf, automated Qt actions placed one item, adjusted its
  scale and yaw, added 13 copies at 0.17 m intervals, undid and redid the
  row and turned one item independently. The row reopened in Play on
  both renderers. A stale layout on disk blocked the first attempted edit.
- On the full island, filtering for **Market** selected 115 objects. A
  snapped drag kept the spacing and rotations. Cancel, save, undo, redo,
  Repeat preview and adding a second set all worked. The layout grew
  from 123 to 238 actors and stayed within the
  [placement budget](EDITOR_SCENE_MODEL.md#stock-a-shelf).
- A second scripted layout brought the total to 142 actors with the bar,
  seating, register, sign, static doors, four rectangular lights, three
  spotlights, a player and a fixed camera with a trigger. Qt Play and a
  relocated export agreed on the player position, facing and camera
  position at all 257 shared input frames across D3D12 and Vulkan.

That 142-actor trial was a partial authoring fixture. The seven appearances were baked
as separate imports. In that trial, glass was opaque, light intensities were approximate,
and the fixed camera did not reproduce all four follow zones. The floor
and solid fixtures had collision. Walls and static doors did not establish
a fully enclosed, interactive interior. The trial did not cover shelter,
ambience, dialogue or a designer working through the full room by hand.

#### Playable main station

The [main station](OUTSKIRT_INTERIOR.md#main-station) retains the count
of 630 interior rows, including all four follow zones, sound and residents.
Its 46 lights comprise 41 rectangles and five spots. Three rectangles on
the counter sections replace the three extra sources inside the bar
pendants. The two doors, local exposure, storefront glass and three freezer
glass assemblies bring the placed total to 637. The [outliner](EDITOR_SCENE_MODEL.md#outliner-correspondence-with-the-unreal-outskirt-map)
follows the fixture supports. The main station and the earlier
authoring trial have separate layouts and packages. See the [surface
and lighting differences](OUTSKIRT_INTERIOR.md#what-carries-over-from-unreal).

#### Performance on the development PC

The following are median / p95 CPU frame times in milliseconds from
renderer profiles on a GTX 1070, RelWithDebInfo, 1280 × 720 at clear noon.
Each comparison used the same saved layout, camera and geometry before
and after grouping compatible draws and reducing animated bounds work.
We used 219 frames per run, excluding startup and capture. Treat these
as short comparisons. The Vulkan and full-detail tails need investigation.

| 123-actor island | Before | After |
| --- | ---: | ---: |
| D3D12 Scene | 18.74 / 21.75 | 9.55 / 10.50 |
| D3D12 Play, stationary | 24.57 / 26.57 | 14.12 / 15.04 |
| Vulkan Scene | 15.01 / 16.30 | 11.99 / 19.15 |
| D3D12 Scene, original stock detail | 18.95 / 22.43 | 15.09 / 24.46 |

The first three rows use 280,182 stock triangles. The original stock
uses 3,931,800. These are two offline asset sets. Both went from 1,924
to 620 render packets. D3D12 Scene median GPU time after the change was
9.30 ms for reduced stock and 15.03 ms for original stock. Keep
station benchmarks
separate from this workload.

During a scripted 115-object move the D3D12 save handler went from
2,312 ms to 8 ms after reusing the loaded scene. Undo and redo each
took about 8 ms. These are single command timings. In the open furnished
room, Play through the first submitted Game frame took 150 ms on D3D12
and 138 ms on Vulkan. Returning to Scene took 16 and 15 ms respectively.
First use of an import can still cause a visible hitch. The row trial
recorded a 447 ms D3D12 frame and a 289 ms Vulkan frame just after placement.

For the furnished room, two eight-second Qt recordings per view and API
used two seconds of warmup. Time from Qt startup to the first submitted
frame was 14.3–14.6 s on D3D12 and 10.0–10.2 s on Vulkan. Stationary
Game p95 intervals between presents were 20.18–20.87 ms on D3D12 and
17.90–18.12 ms on Vulkan. Scene p95 was 15.16–15.40 ms and 19.41–22.95 ms
respectively. Vulkan Scene spent a median 5.65–5.94 ms in present wait.

The same walk through the 142-actor room at Medium gave these median /
p95 renderer profile times in milliseconds across 230 frames per run.
CPU and GPU work overlap. At 1080p, median GPU time alone exceeds the
16.67 ms budget for 60 fps on both APIs.

| Renderer and resolution | Qt Play CPU | Runtime CPU | Qt Play GPU | Runtime GPU |
| --- | ---: | ---: | ---: | ---: |
| D3D12 720p | 18.43 / 19.95 | 17.95 / 19.43 | 13.45 / 15.87 | 13.30 / 15.92 |
| Vulkan 720p | 16.55 / 20.35 | 16.43 / 17.49 | 14.22 / 16.58 | 13.98 / 16.59 |
| D3D12 1080p | 18.87 / 23.74 | 18.27 / 20.86 | 17.42 / 19.83 | 17.66 / 19.50 |
| Vulkan 1080p | 21.29 / 27.19 | 21.44 / 27.19 | 20.39 / 23.18 | 20.32 / 22.83 |

#### Fixture checks on 14 December

The furnished room trial
started from an empty bay, attached a new row, moved the island and
checked overhangs, collisions and overrides. It used an unplaced
two-slot source to test reimport, including replacement of a color map
and a change to the slot geometry. It also exercised picking through
glass, light groups, shared Inspector fields, undo, save and reopen.
The test used automated Qt commands on copies. It leaves hands-on
usability and the physical reach of a player to be judged.

The [frame study](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/agent-work/lighting-foundation/2026-12-14-frame-pacing.md)
found long D3D12 intervals even when GPU work got cheaper. The
[scaling study](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/agent-work/lighting-foundation/2026-12-14-scene-scaling.md)
separated repeated furniture from animated people. Both used the test workstation.
Keep these results separate from the development PC numbers above.

The loaded freezer trial
moved 132 attached objects with one cabinet. Two positions raised
door warnings and changed how far the player walked. A third cleared
the entrance and left a sign conflict. **Frame Pair in Scene** lets
you see both objects through an intervening wall. The test covers
the entrance in one direction. It leaves the route through the shop
and back to the street open for review.

#### What to try next

1. On a working copy, [stock a shelf](EDITOR_SCENE_MODEL.md#stock-a-shelf)
   by hand, [pick a bottle through glass](EDITOR_SCENE_MODEL.md#pick-a-prop-behind-glass)
   and adjust the cabinet lights. Count selections you have to correct
   and where you have to leave the viewport. Undo and redo a cabinet move,
   reopen and check the stock, lighting, glass and collision.
2. Use [Walk From Here](EDITOR_SCENE_MODEL.md#test-the-layout-in-walkthrough)
   on both sides of the door. Enter, walk to the counter, turn and leave
   again. Try a corner approached diagonally. Check any unexpected stop
   against the collision preview. Keep track of warnings that describe
   deliberate contacts such as decals.
3. When adding different characters, repeat the
   [density measurements](TEST_PLAN.md#measure-furniture-and-residents).
   Vary mesh, animation and behavior separately. Keep the same camera,
   quality, starting point and route in the control runs.

### Other authoring work

- **Build a second encounter with the tools.** Import a hand-rigged character and clips, then bind mesh, idle/walk/run, reaction clips and sockets in a character resource. Create new encounter/roster, move, item and spawn data in editor forms. Use the existing C++ rules extension for new mechanics. Save, reopen, and play the encounter without changing engine source.
- **Author one complete battle action and one short scene.** Add a timeline that handles actor/clip, camera, event, VFX and sound tracks. Recreate a small action from the current game, including its impact sound and target reaction. Use the same primitives to author a departure or dialogue shot. Edit the timing, scrub it, and confirm that the change is visible in play.
- **Make surfaces, UI and effects editable assets.** Start with a layered ground or weather surface, a HUD panel with a live HP binding, and an editable particle effect with a sound cue. Support the data types and previews those three assets exercise, then add scope when another game workflow needs it.

Blender, a paint editor, a DAW and ordinary C++ remain credible manual tools. Phlosion should own the import, composition, replacement, preview and play loop. That division follows the product direction's emphasis on human spatial composition and precise correction, with optional AI services feeding the same assets and commands. [Phlosion product direction](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/PRODUCT_DIRECTION.md)

## Verification

The December 5 workbook used a fresh read-only editor CLI inspection on the development PC with the installed picker bindings. The default asset and object IDs were reconciled against the installed Qt capture. Existing worktree edits in Landscape and Mesh Paint were part of the source snapshot. Editor capability statements are based on the reported fields, adapter code and existing verification evidence. This was a coverage audit. Scene editing and standalone playback were not rerun for each row.
