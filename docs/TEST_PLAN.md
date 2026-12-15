# PokemonCyberpunk test plan

[Development guide](README.md) · [What CI checks](DEPENDENCIES.md#continuous-integration) · [Rendering priorities](VERTICAL_SLICE_RENDERING_ROADMAP.md)

## Current Windows checks

Run `py -3.13 tools/game_assets.py verify` to check a [restored game](ENVIRONMENT_ASSETS.md#restore-the-game).
`CyberpunkGameAssets` exercises restoration, conflict handling, mount safety and
cast selection with a temporary depot. It runs in source-only builds too.

Run the game contracts from the repository root after building the game and
the matching Qt editor. The [dependency guide](DEPENDENCIES.md) covers the
locked build and private inputs. D3D12 and Vulkan are enrolled on Windows.

The portable `CyberpunkStationLayout` test loads the checked-in resident
roster against four empty model files under `build/station-resident-fixture`.
This exercises timing, undo, redo and lookup after reordering. It does not
decode a model. Configure with private tests enabled and the station content
present to check the real paths. Reconfigure after restoring content.

```powershell
ctest --test-dir build -C RelWithDebInfo --output-on-failure --no-tests=error
foreach ($api in 'd3d12','vulkan') {
    ./tools/Launch-Editor.ps1 -SkipBuild -Renderer $api -Probe
    ./tools/Verify-Outskirt-Encounter.ps1 -Configuration RelWithDebInfo -OnlyRenderer $api -OnlyAspect 16x9 -BattleRules -OnlyPhase command -SkipReport
}
```

These probes cover the default station in Qt and the battle command phase
in both hosts. For the full encounter matrix, omit the renderer, aspect,
phase and report filters. Run the separate scripted matrix without
`-BattleRules` to check the recovered reference under fixed legacy
lighting. Both hosts render two startup frames before the measured
simulation ticks. Verify the original cast, impact glow and exact
host agreement. The interactive matrix and the authored station
weather checks exercise the connected lighting path separately.

Check **Scene / location** in Qt by switching from the main station to
the Colosseum reference, then Rebuild, then back to the main station.
Only the reference should enable the opening and interior. Check that the
station fixtures return and that switching alone leaves both layouts intact.
An empty Rebuild can list the same available model imports as the main
station. Verify the empty grid, authored-only layout, zero placed actors
and zero colliders before placing a pawn. The import inventory alone
cannot tell you which actors appear in the viewport.

For [Rebuild](EDITOR_SCENE_MODEL.md#landscape), preserve any saved test
layout before starting from the empty grid. Create neutral ground, assign a
recipe, paint, undo, reopen, and check collision in Play with a player pawn.
Compare a palette round trip on both APIs. Verify that the main station and
reference layout remain unchanged. For [character review](EDITOR_SCENE_MODEL.md#character-review),
check the loaded model and profile identities before comparing motion.
On Windows run `tools/Launch-Editor.ps1 -SkipBuild -Probe` with the Qt
executable and each renderer, then repeat with `-ProbeSceneSwitch`. Expect
V004 in the station, eight hair guides, 3,529 guided feathers and zero coat
pin error. The scene switch probe checks that only the reference loads the
recovered Wes. In a relocated review, check that the ally trainer uses the
same model as the station player and that the send-out selects Anim22
(clip 2) with guided hair active.

### Static import through export

Run `PhlosionStaticModelImportContracts`, `PhlosionQtStaticModelImport`,
`CyberpunkStationLayout` and `CyberpunkReviewImports`. For the
[full trial](EDITOR_AUTHORING_AUDIT.md#import-and-placement-on-12-december)
use a disposable project and a new opaque textured prop.

1. Record the real station and Rebuild layout hashes. In the copy, start
   from an empty grid, add a walkable floor and a player, then import
   into `fixture`. Check that the reference scene disallows placement.
2. Use `PhlosionSceneEdit --assets` with `--scene=outskirt/rebuild`.
   The Placeable filter must include the mesh and exclude its material
   and texture. Prepare a placement plan from its project path, object
   list and layout revision. Apply it in Qt with `--apply-asset-placement`.
   Undo, redo, move, reopen, reject the stale plan, then repeat with
   a fresh plan and a different position.
3. Compare Scene and Game before and after a texture revision on both
   APIs. Verify the instance transforms, shared asset path and material
   slot ID. Try a stale revision and missing input. Confirm unchanged
   bytes. Compare two clean cooks of the accepted revision.
4. Export the copy using its saved layout and current asset inspector.
   Verify the inventory, relocate the package and launch without source
   bindings. Check both instances at the same camera. Omit old resources,
   source files and editor binaries. Compare the original layout hashes.

### Check the furnished main station

Use the prepared main station on each enrolled renderer. Run the layout
and door checks from the game root after building and staging the plugin.

```powershell
tools/Verify-Station-Layout.ps1 -Stage plan
tools/Verify-Station-Layout.ps1 -Stage attachments
tools/Verify-Outskirt-Station-Probes.ps1 -OnlyProbe door -OutputRoot .phlosion/agent-work/door
py -3.13 tools/verify_outskirt_station_probes.py .phlosion/agent-work/door --groups door
```

The door replay uses a temporary layout with the approach moved to the
entrance. It exercises the moving leaf, player crossing, camera zone,
freezer emitter, four animated residents and the shared dialogue roster
in Qt Play and standalone. Check the [room route](OUTSKIRT_INTERIOR.md#main-station)
in both directions. Wait clear of each trigger and confirm the door closes.

For a save/reopen check, use a copy. Select **Market Antidote 1**, move it
0.025 m along X, cancel and repeat. Commit, undo, redo and reopen. Check
that the other bottles stayed put and the main layout hash is unchanged.
Repeat from a clean copy with **Market island** selected instead. Check
that the products now move by the same distance, including after reopen.
With guides off, click a Fresh Water bottle behind the first freezer
pane. Check its ID in the Outliner. Shift-click the same spot and select
the glass. Ctrl+Shift-click to add the bottle. Repeat and cancel to
check selection survives. Show guides to pick a nearby light. Repeat on
another shelf after moving a bottle and check the updated position.

Turn on **View > Show Selected Collision**. Select **Market island**,
increase its collision half depth by 0.125 m in a copy, undo, redo and undo.
Only the solid outline should grow. Inspect the front door with guides
hidden. Check the fixed purple sensor and the amber travel against the
opened panel in Play. Select **Finished walls** and check the opening
to the stockroom. Use both graphics APIs. This switch must leave the
scene file alone and never draw on the Game tab.

Select both stand doors and open **Edit Shared Properties**. Disable
**Open on approach**, preview and cancel. Check that both still open in
Play. Save the same change, undo, redo and undo. Repeat with a one-degree
yaw offset on display freezers 1 and 2. Expect 264 dependent rows. Verify
the third freezer stays put. Try an invalid angle and check that Preview
and Save both stay disabled. Compare actor IDs and values after reopening.

On a copy, open **Fixture Lights** from **Display freezer 1**. Compare
the eight lights at 60% with saved and temporarily muted lighting. Search
for one light and check that the other seven return to their saved values.
Cancel and verify the layout hash. Repeat without filtering, save, undo,
redo and reopen. Check the second freezer and the strips are unchanged.

Move **Service bar** and verify the lights follow the strips. The station
layout CPU test checks nested movement and rotation, parent removal,
undo, bad links and the contribution of every light. Inspect both ceiling
and floor from the entrance and the bar from the center aisle. Watch for
grey wedges over the tiles and lights dropping out during camera turns.
Face the bartender to test dialogue and the counter patron for Yes/No.

With both doors shut, look in from the forecourt at noon and at 21:00.
Check all four panes, including an oblique view. The people, stock and
lit cases should be visible behind the frames. Look out from the booths
at the road and pumps. Walk the perimeter and check the teal lower wall,
stripe, bar menu and route sign for patches of the outer shell. Change
the intensity of a pendant spot and an aisle strip on a layout copy.
Check the bulb, reflector and counter together. Turn off both sources
on one pendant. Its neighbors should stay lit. Look up from below the
rim and check for bright spots on the ceiling mounts. At 21:00, face
the bar and swap the order of the three bulb lights and three bar spots
in a copy. This changes which lights get shadow maps. The bartender's
face should remain lit under the center bulb. Check that each
bottle sits on a board, clear of its light strip and the menu. Inspect
the short booth upholstery and both window stools. Check the exterior
canopy lighting again after leaving.

For the freezer check, compare Scene with Play across the three cases
and from outside. Check the water landscape labels, striped lemonade,
frost at the glass edges and stock visible through the six-pack wrap.
At noon, inspect the Soda Pop in both end cases. The blue cap, seal,
wave label and clear neck above the pale liquid should read separately.
At night, compare the three adjacent six-packs. Watch for bright points
on the dividers and diagonal shadow bands across the stock. Move a
freezer in a layout copy and confirm its glass, lights and stock follow.
Moving one bottle in a layout copy must leave it independently selectable.
Confirm the edited arrangement in Play. Watch the renderer counters for
allocation failures and compare timing under similar host load.

### Stock a shelf and measure Play

Use a disposable project as above. Keep a clean copy of the shelf layout
for repeat runs. Follow [Stock a shelf](EDITOR_SCENE_MODEL.md#stock-a-shelf)
on D3D12 and Vulkan. Run `CyberpunkStationLayout` for limits, transforms,
collision updates, history and invalid edits.

1. Place a level shelf with an empty top. Try dropping a new import on
   its front face. Expect a diagnostic and no actor. Make an external
   edit to the copy's layout, then try a valid drop. Verify that the
   newer file survives. Reopen, drop on the top and check the exact
   support height, box, pivot and individual rotation.
2. Place the item in a folder. Preview 13 copies spaced 0.17 m along Z.
   Cancel and check the original selection, layout and file. Repeat and
   accept. Check 14 different IDs with the same mesh and folder. Undo
   and redo once. Turn the first item, reopen in Play and check that
   the other 13 kept their angles and spacing.
3. With the [stocked island](EDITOR_AUTHORING_AUDIT.md#what-worked-in-qt-on-12-december),
   filter for Market and press Enter. Check 115 selected objects. Drag
   Move with Snap, cancel with Escape, then commit a second drag. Compare
   the common offset and every rotation. Undo and redo once each. Toggle
   guides with G. Check a repeated group against the 768-actor and
   192-slot budgets, then undo it before testing Play.
   In a disposable copy of the **main station**, select Market Super Potion 1.
   Inspect its source slots, then use [Material Tint](EDITOR_SCENE_MODEL.md#change-a-mesh-color).
   Cancel a change and confirm the file is unchanged. Select all 18 copies,
   create a shared color and change it from one member. Give one item its
   own white tint. Check 17 linked items, undo to 18 and redo to 17. Compare
   the complete actor records after undo and redo. Reopen in Scene and Play.
   Check the other types of stock and the unlinked bottle against a control
   image. Repeat from a clean copy on each numbered surface. Check that
   slot 0 affects the sprayer, slot 1 affects the body and neither edit
   changes the other slot, whole-mesh tint or source asset. Compare the
   exported layout bytes with the saved scene. Verify a shared color
   across a slot and a whole mesh. Reimport a two-slot fixture with one
   revised base color. Keep the order fixed and confirm that each override
   still multiplies its intended source color.
   In a freezer copy, tint just one Soda Pop, then use different colors for
   all 96. Compare the adjacent bottles, wrappers, case membership,
   triangle count and transparent surfaces with the same unedited camera.
   Restore the disposable copy before the following color checks.
   Compare the [seven item colors](OUTSKIRT_INTERIOR.md#what-carries-over-from-unreal)
   at noon and at night. Inspect both sides of the metal heads and the
   curve where the pump meets the reservoir. Look for angular highlights,
   color bleeding past the nozzle and missing liquid levels. Move one
   remedy, undo, redo and reopen. Glass and fill must follow the item.
   With the private interior installed, `CyberpunkStationLayout` checks
   material slots, vertex colors, normals and the 2,000-triangle limit
   per item. The same test checks both stock levels, the switch thresholds,
   the island panel and the combined freezer geometry budget.
   In Play, approach the shelf, look along both edges and turn toward the
   freezers. Check for disappearing top rows, flicker and mismatched
   glass. In the runtime report, `environment.stand_stock` records full
   and reduced counts, hidden items, and triangles for the selected groups
   versus those same groups at full detail. `transparent_surfaces` includes
   all panes, wrappers and bottle layers in the scene.
4. Compare empty, shell, shelf and stocked layouts at the same Scene
   camera, lighting and resolution. Record time to first present, first
   placement, edit and undo times, first Play, return to Scene, peak memory
   and [frame timings](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/EDITOR_PERFORMANCE.md).
   Report original and simplified geometry separately. Compare the same
   input replay in Play and a relocated export by input frame, including
   facing, position, camera and asset failures. Recheck the original hashes.

### Check shelf placement and assignments

In a disposable main station, run `CyberpunkReviewImports` and
`CyberpunkStationLayout`. Repeat the following in D3D12 and Vulkan.

1. Select the 18 Super Potions, lift them 5 cm, then press **End** in the
   viewport. Check the support height of every item. Repeat with the menu.
   Expect no second save. Undo and redo the snap. Reject a group with a
   missing support, a steep surface or a selected parent with children.
   Keep the four tilted Super Potions on their slanted shelves. Check
   all 114 island items against the shelf, including nozzle overhangs.
   Also open **Check Placement**. Preview the drop and compare support
   names, gaps and edge samples. Cancel and check the saved bytes, then
   save and undo. Move one item partly over the edge with a lower shelf
   below it, a second through a divider and a third into a door swing.
   Check the warnings, select flagged objects and verify the selection
   and unchanged save. Clear each obstruction and repeat the checks.
2. Use **Fixed gap from low edge** on one row along Z. Enter 0.035 m.
   Test cancel, apply, undo and redo. Use Repeat along +Z with two copies
   and the same gap. Check the edges of rotated and scaled objects.
3. [Assign a different material](EDITOR_SCENE_MODEL.md#borrow-a-material-or-a-texture)
   to one slot on all 18 copies. Override one color map and reset it.
   Verify selection, tints, UVs, lights and other slots. On the Soda Pop
   label (slot 2), borrow the Fresh Water map (slot 5) for 96 copies.
   Restore one. Inspect the other 95 plus the transparent surfaces and
   compare the saved layout, reopened Play and standalone. Discard the
   diagnostic finishes.
4. Reimport a two-slot source with a revised map, then exchange its
   geometry between slots and finally remove the map. Verify that the
   update follows the map and that the last two revisions show the
   imported target with an inactive link. Reassign or restore it.
   Export with the last placement of a required source removed. Check
   the source dependencies and that the original layout bytes survive.

### Measure furniture and residents

Run `CyberpunkStationDensity` to check the fixture and result validation.
For actual frame timings use the [density tool](../tools/review_station_density.py)
on an idle benchmark machine. From the game root in PowerShell, choose
two unused paths for the environment and output.

```powershell
$bindings = Join-Path $env:TEMP 'station-bindings.json'
$output = Join-Path $env:TEMP 'station-density'
./tools/Launch-Editor.ps1 -OutskirtStation -SkipOpening -ExportPreparedEnvironment $bindings
py -3.13 tools/review_station_density.py $output --bindings $bindings --require-shared-poses
```

Use `--runtime` and `--engine` for other builds. The default runs all
enrolled renderers. Use `--api` to isolate one. Each run writes separate
inputs and a profile under the new directory. Read `density.json` for
device, runtime and layout identity, median and slow frames, CPU time
for actor preparation, scene collection, view planning and actor draws,
as well as the last reported packet count. Check the pose sample count
and the CPU and GPU completion intervals alongside frame times. The
tool also records the final object and view request counts. Each variant must stay on the same device and add the
expected number of objects relative to its renderer's original room.
Check the walk, camera, graphics preset and hardware before comparing runs.

Copies of the four residents use the same clips and simulation time.
`--require-shared-poses` checks that a larger crowd still evaluates
the original number of poses. Omit it when measuring an older runtime.
Each resident must still have its own placement, visibility and motion
history.

Add `--include-staggered` to repeat the 4, 12 and 24 extra residents
with a different idle time on each copy. The original four keep their
authored zero offsets. The tool checks each sample time in the final
frame. Combine both options to also verify that each independent time
costs one extra pose. These cases isolate animation sampling. They do
not simulate additional AI or navigation.

The walk holds W through the door at 1080p medium. It measures frames
31–181 after startup. The stress layouts add 12, 24 or 48 non-solid
chairs or 4, 12 or 24 copies of the four animated residents. These
deliberately dense rows test rendering and preparation. They cannot
predict AI, pathfinding or the cost of many different hero rigs.
Repeat with fresh output directories to check variance.

### Compare a turn in Play with the standalone game

Use the disposable density layouts for the original room, 24 synchronized
copies and 24 staggered copies. Load the same layout in both hosts. Use
the station encounter, Medium, 1280 × 720, fixed 60 Hz input, clear
weather at 21:00, no rain, camera yaw −π/2 and pitch 0.18 radians.
Keep the ordinary full Play scenario. Walkthrough has a different startup.

| Replay event | Runtime frame | Qt frame |
| --- | ---: | ---: |
| Focus, hover and viewport focus on | 1 | 1 |
| W down / up | 7 / 181 | 10 / 184 |
| Mouse down | 184 | 187 |
| Horizontal motion +15 per frame | 185–219 | 188–222 |
| Horizontal motion −15 per frame | 230–264 | 233–267 |
| Mouse up | 266 | 269 |
| Record state and image | 333 | 336 |

Run the runtime for 334 frames and Qt for 339. Compare simulation ticks
31–330 for timing. At capture, verify tick 333, player position, camera,
base clip and the individual resident times. Check the number of views
in `motion_history.rendered_views` before comparing cloth, hair or pixels.
If startup changes, remeasure the offset. These frame numbers describe
the [14 December trial](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/agent-work/lighting-foundation/2026-12-14-scene-scaling.md#compare-full-play-and-standalone).

For the separate history check, start only the automated Qt process
with `PHLOSION_EXPLORATION_CAPTURE_DRAW_FROM=4`. Leave the standalone
run unchanged. Check for 331 rendered views at tick 333 in each
report. Compare the animation and motion history independently
of the final image. Restore the usual environment before timing.

### Check frame pacing at the freezer and market island

Use the same prepared environment and hardware as the density test.
Run [the timing tool](../tools/review_station_pacing.py) from the game
root. Choose a new directory for each test. Both views use the shipped
station and a temporary player start. Each process renders 810 frames
at 1080p Medium, 21:00, clear weather. Keep image capture and detailed
profiling separate.

```powershell
$output = Join-Path $env:TEMP 'station-pacing'
py -3.13 tools/review_station_pacing.py $output --bindings $bindings
```

The default runs both views twice on each enrolled renderer. Choose
`--api d3d12`, `--view cooler` or `--view shelf` to narrow it.
To compare executables that use the **same content and shaders**, add
`--reference <old-runtime.exe>`. The order alternates each round.
Use `--rounds 4` to repeat both orders. Check that each executable
can load its matching DLLs. The tool rejects changes in the camera,
device name, graphics settings, object count, visible stock and player
triangle count within a view and renderer.

Read `pacing.json` for per-run and pooled intervals from frames 31–810.
Compare CPU and GPU interval p95 and the number over 33⅓ ms alongside
median GPU time. The same device name alone does not establish comparable
driver, thermal or background load. If the GPU slows down as it warms
up, repeat with `--cooldown-seconds 60` and record the GPU temperature,
clocks and thermal limits separately. The tool idles before each process,
including the first, and records the interval in the report. A fixed
pause does not guarantee equal temperatures. Compare these runs
separately from a sustained session. See the [December timing study](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/agent-work/lighting-foundation/2026-12-14-frame-pacing.md)
for the limits of the measurement.

Each run and pooled group also includes `host_intervals`. Choose the
same threshold in both builds. Compare `at_or_below` and `over`
separately. The test uses strict thresholds of 25 ms, 30 ms and
1,000 / 30 ms. `longest_over` counts consecutive long intervals within
one process, restarting at a frame number reset. Empty groups only
report zero samples.

The four mean times in `mean_host_ms` add up to the mean CPU interval.
`between_frames` measures the elapsed time from the last CPU completion
until the next frame starts. `begin` includes setup, fence waits and
image acquisition. `present` covers measured presentation calls in
this CPU frame, which can present an earlier image. `other_in_frame`
covers the remaining wall time. This can include scheduling delays.
Do not add fence waits again or sum GPU work with these host times.
See the freezer comparison.

### Hair contact replay

For a new model, first [check the guide bindings and compare hair detail](WES_DETAIL.md).
The shelf comparison covers an idle character. Use this replay to check motion.

Check the installed profile against [the source settings](../config/characters/wes_hair_guides.json)
and its model hash before testing. Use the [field replay](../tests/outskirt_hair_contact_replay.json)
as the absolute `--input-replay` path in a prepared station runtime with
`--case=outskirt-encounter --hidden --frames=370 --width=640 --height=360 --quality=high`.
Set `PHLOSION_EXPLORATION_AUTOMATION=1`, `PHLOSION_WORLD_WEATHER=clear`,
`PHLOSION_WORLD_ENVIRONMENT=noon` and `PHLOSION_WORLD_HOUR=12`. Run with
`PHLOSION_WORLD_WIND_SPEED` unset and again at zero. Give each run a
separate `--pose-trace=<path>`. Check for idle, walking, running, eight
guides and zero coat pin error.

The December fit check
sampled field ticks 35, 103, 106, 119, 126, 136, 143, 163, 204, 208, 210,
211, 212, 213, 214, 216, 220, 233, 255, 305 and 365. Inspect the left
temple at 212–214, 216 and 220 and the shoulder at 233. For the
[scripted battle gust](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/CHARACTER_RENDERING_ROADMAP.md#direction-changing-gust-during-the-existing-send-out)
inspect both wind inputs at every tick from 1006 through 1110 at 60 Hz.

The pose trace reports guide and cloth state. To measure intersections,
capture the skinned palettes with a diagnostic build. Test mobile
close-detail temple ribbons against the head and nape ribbons at both
detail levels against the upper jacket. Check each intersection against
the base texture's alpha cutoff. Record crossings by tick and draw.

### Hair silhouette and frame time

For the [1080p comparison](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/CHARACTER_RENDERING_ROADMAP.md#full-hair-silhouette-in-motion),
use the pinned station player and trainer, High quality and clear weather
on D3D12 and Vulkan. Run the [field replay](#hair-contact-replay) at
1920 × 1080 with normal wind. Capture frames 62–141, 188–260 and 276–330
to include both sprint turns, the walk and each stop. In the
[send-out review camera](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/CHARACTER_RENDERING_ROADMAP.md#moving-silhouette-and-collar-clearance)
use the scripted gust at 17:00 and capture ticks 1006–1150. Separate
ticks 1071 and 1072 at the camera cut. The guided gust and camera are
local diagnostics outside the standard battle.

For appearance, pair the final color with that frame's surface IDs.
Resolve the current hair draw IDs from the 85 groups in the published
detail map. Compare coverage and pose traces before measuring color at
matching screen coordinates. Keep comparisons within each API.

For timing, disable readbacks and pose tracing. Set
`PHLOSION_RENDER_PROFILE_PATH` to a different file for each run. Use
370 field frames or 1160 battle frames with steady 12 m/s wind and
`PHLOSION_BATTLE_CAPTURE_FAST_FORWARD_UNTIL=925` for battle only.
Use the engine's [profile summary](https://github.com/AdamWentworth/PhlosionEngine/blob/main/tools/render/summarize_frame_profile.py)
with `--require-view field-view --warmup 60 --samples 270` for the
field or `--require-view battle-view --warmup 960 --samples 200` for
battle. This checks that the view appears at every serial in the
window. The older `--view` option filters before counting warmup
and gives different frames when the replay skips ahead. See the [GPU results](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/CHARACTER_RENDERING_ROADMAP.md#field-and-send-out-gpu-time)
for the separate shader comparison.

Repeat the battle window with the regular camera. It cuts away from
the trainer earlier and spends more time showing effects. Hold field
frame 109 and close-up frame 1041 for a separate breakdown of opaque
scenery, foliage, hair and the rest of the actors. Keep readbacks,
fixed poses and added per-draw timing out of the moving performance
runs. Reverse build order between pairs and compare the median of the
run statistics per renderer.

For [surface reuse](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/agent-work/character-rendering/2026-12-12-frame-time.md),
check clear and heavy rain. Include frames 1080, 1129 and 1150 in the
regular battle. Inspect weather behind the floor and scenery when effects
clear depth, then verify the release and growth of all four actors.
Compare motion and evaluated material data as well as coverage. Repeat
the unchanged build before attributing color differences to a patch.

## Sandstorm battle-effect visibility (2026-11-06)

Capture the opening at battle tick 540 and actual Swift and Tackle
impacts during full Sandstorm in the runtime and Qt on D3D12 and Vulkan.
Require visible glows or sparks at each projected recipient as well as
the active effect count. Keep the complete arrival and field return
check. Cover dawn, noon, night, all tiers, the lit canopy and clear and
rainy conditions. Release qualification requires the published programs.

The December 12 locked-build checks used the station at 832 × 468.
At noon on Medium, Espeon's Swift began damage at action tick 244.
At 254 both effects were active but the stars had yet to appear.
At 274 both recipients showed flashes. Zigzagoon's Tackle reached
damage at 205. Its single impact was visible at 214. These are action
ticks for the configured actors. Other actors have different timings.

Use the opening's blue tint against the sand and the bright, low-saturation
impact regions on the recipients to check visibility. The golden sand
can pass a warm-color mask by itself. Keep the separate clear-weather
arrival thresholds. The heavy rain checks used High at 17:00 and battle
ticks 540 and 1077. See [shader coverage](ENVIRONMENT_ASSETS.md#december-12-shader-coverage)
for the D3D12 preparation limits.

CyberpunkSandstormPrivate bounds the shared scene's directional/sky radiance
through the whole day and partial weather blends, and checks that storm
adaptation preserves the scene's exposure limits/compensation. The prepared
profile remains untouched; its high-range sunlight/sky inputs are converted
into the normalized game domain. Temporal readback includes the GPU display
exposure so a future units regression is distinguishable from missing draws.
