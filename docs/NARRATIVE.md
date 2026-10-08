# Outskirt narrative preview

The editor launcher enables the Outskirt Stand departure. Wes spawns on the open
ground at `(0.1, 0.9, 8)` with normal field controls and the truck already parked.
Walking within 1.25 metres of `(0.1, 0.9, 3.3)` starts the scene once. The trigger
uses player proximity, not elapsed time or confirmation input. Folly and Trudly leave
the stand, speak, board the recovered truck and depart with the sack. Willie
waits on the open ground east of the truck at `(3.5, 0.9, 3.4)`; his existing
E/A battle interaction resumes after the scene.

Controls: Enter, E or controller A reveals/advances dialogue. F6 resets the
field placement and rearms the approach trigger; F7 skips an active scene. Movement, camera input,
field menus and battle interaction are locked while the scene owns the field.
Normal R reset after completion does not replay it. Stop/Play creates a new
preview session and rearms the opening. This is session state, not a campaign
save system. `Launch-Editor.ps1 -SkipOpening` retains the isolated older field
fixture for development.

## Authoring and ownership

`config/scenes/outskirt_story.json` owns the spawn/approach trigger, step IDs, camera presets, actor models,
animation clips, positions, turns, attachments and retail message IDs. Edit the
file and relaunch the game/editor to reload it. Every step explicitly binds all three
actors. Keys use 60 Hz ticks and metres. They interpolate position and yaw;
visibility, animation and attachment change at the key. Nonlooping clips clamp
at their final sample. Attached characters follow the truck's animated
`Bone_01` motion relative to its bind pose, so both occupants stay with the
vehicle throughout departure.

The engine's `Phlosion::Narrative` owns only deterministic step/page progression
and text reveal. `OutskirtStory` owns validated scene bindings, presentation
state and diagnostics. `ExplorationSession` owns field input and lifecycle;
`ExplorationPresentation` owns imported models and GPU resources. No Pokemon
names, assets or dialogue live in the engine.

`PHLOSION_OUTSKIRT_STORY_JSON` selects the scene and
`PHLOSION_OUTSKIRT_STORY_ROOT` selects its private package. Both are set by the
launcher. Missing configured inputs or invalid bindings fail explicitly.
The ordinary legacy encounter tests do not enable this optional story package.

## Private source package

The default depot is
`D:/ProjectData/Research/PokemonColosseum/OutskirtOpening`. Dialogue and models
are recovered locally, never committed as extracted game payloads. Recipes in
`PokemonGCAssetResearch/tools/colosseum`:

1. Run `recover_outskirt_story.py --archive <S1_out.fsys> --depot <depot>`.
2. For `hunter_m_b3`, `hunter_m_b2` and `truck_b1`, run Blender in background
   with `--python import_outskirt_story.py -- <depot>/source <depot>/assets <name>`.
3. Run `prepare_outskirt_story.py --depot <depot>` using the established private
   Pillow environment. This reuses the cast export/material preparation path.
4. The field UI recovery recipe publishes `font0`, including the original
   `0x2031` anonymous speaker symbol. Story dialogue uses this message font,
   33-pixel line spacing and the same recovered soft panel as battle messages.
   It does not resize the viewport. Modern wide layouts extend the panel while
   retaining its vertical layout and text margins.

The importer uses the existing qualified importer under the research depot.
The package contains `dialogue.json` and three
`assets/<member>/output/<member>_engine.glb` models.

## Fidelity and verification

Recovered: source models (including the animated sack), boarding/seated and
truck departure clips, scene order, dialogue IDs/pages, scripted placements and
camera positions/rotations. The live Dolphin camera confirms a 30-degree field
of view. Reference frames and camera reads are in the private
`20261007/live-v2` evidence directory.

Folly uses clip 2 with a walking path speed matching Trudly's. Clip 3 has almost
no fore/aft foot displacement in this recovered model; it is not a valid walking
substitute. A private asset contract samples both foot joints over the selected
cycle, in addition to native captures at different walking phases.

Adapted: walking durations and interpolated paths, the authored proximity radius,
player/Willie placement, dialogue reveal speed, wide panel layout and modern
viewport aspect. Existing approximate field materials/lighting are
retained. The retail vehicle/footstep sound track has not been recovered for
this scene. These are not claims of frame-exact retail playback.

`tools/Verify-Outskirt-Story.ps1` captures exit, dialogue, boarding, seated
occupants, departure, restored controls/menu and Willie's battle in both hosts
on all three renderers. The JSON oracle checks the expected phase, page,
imported actor/clip inventory, attachment state, field lock and battle entry.
`-OnlyPhase`, `-OnlyRenderer`, `-RuntimeOnly`, `-EditorOnly` and `-Aspect 21x9`
allow focused captures. Output lives under `artifacts/outskirt-story`.
The capture-only draw warmup skips early rendering while replay simulation
continues; normal interactive playback always renders every frame.
