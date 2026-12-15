# Project guide

[Project overview](../README.md) · [Development guide](README.md) · [Setup](DEPENDENCIES.md) · [Choose a scene](#choose-a-scene) · [Launch the editor](#launch-the-editor) · [Play controls](#play-controls) · [Repository map](#repository-map) · [Test plan](TEST_PLAN.md)

Commands assume the game root unless a section names another directory.
The main station, reference and Rebuild have separate saved layouts. Use
a disposable copy of the relevant layout for experiments.

## Choose a scene

The [project descriptor](../phlosion.project.json) defines three locations.
A fresh profile opens Outskirt Stand. The Qt editor remembers the last
location that finished drawing. Use **Scene / location** to switch.

| Location | Purpose | Scene ID |
| --- | --- | --- |
| Outskirt Stand | Main playable station with the prepared environment and saved edits | `fixture/scene` |
| Outskirt Stand (Colosseum reference) | Recovered layout, opening sequence and interior for comparison | `outskirt/colosseum` |
| Outskirt Stand (Rebuild) | Independent workspace for testing Qt authoring tools from an empty grid | `outskirt/rebuild` |

For a ground-up test, follow the [Rebuild workflow](EDITOR_SCENE_MODEL.md#landscape).
The [authoring audit](EDITOR_AUTHORING_AUDIT.md) distinguishes in-editor
edits from assets and inputs prepared elsewhere.

## Main station and launch settings

Open **Outskirt Stand** and expand **Outskirt Stand → Interior** in the
Outliner. Walk through the front door to explore the shop and bar. Face a
resident and press **E / controller A** to talk. The stockroom leads to the
rear exit. See [the main room and the Colosseum reference](OUTSKIRT_INTERIOR.md)
for controls, authoring and verification.

The detailed Outskirt Stand exterior includes the four-pump
fuel station, bar, independently controlled lights, fully textured desert ground,
sparse rock clusters, mixed animated shrubs/grass and a worn asphalt road with
dusty shoulders across the frontage.

Normal launch uses [pinned prepared environment packages](ENVIRONMENT_ASSETS.md),
without the research checkout, raw captures or Blender source scene. This also applies when
selecting PokemonCyberpunk in the Phlosion project picker. The first local Qt
launch prefers Direct3D 12 and falls back to Vulkan. Later launches use the saved
renderer choice. Pass `-Renderer vulkan` or `-Renderer d3d12` to select a renderer
for one launch.

## Launch the editor

Use the **Phlosion Editor** shortcut, then choose **PokemonCyberpunk**.
The picker runs this project's setup with the Qt build it started from.
For a local source launch, configure the engine's `vs2026-qt` preset with
your MSVC Qt kit once. Then run the launcher from this repository.

```powershell
.\tools\Launch-Editor.ps1
```

Use `-OpenSceneView` to start in Scene. For layout checks, choose
**Walkthrough (no battles)** before **Play Game** or launch with
`-Walkthrough`. This loads the main station and skips encounter setup.
Choose **Stop Game**, then **Outskirt Stand** and **Play Game** to test
the full encounter. The ordinary launcher still starts full Play.

On Linux, configure the game with the matching engine and dependency checkouts
and the same build configuration as the Qt editor. From the game checkout,
stage the native modules into the project's descriptor directory with
`cmake --build build --config RelWithDebInfo --target CyberpunkStageEditorModules`.
With the prepared content and Game environment configured, open
`phlosion.project.json` in the Linux Qt editor using Vulkan.
When using `tools/launch_qt_editor.py` on Linux, `--scene-view` also opens
the Scene viewport and waits for Play.

## Play controls

Click the **Game** viewport after starting Play. Controls depend on the current mode.

| Action | Keyboard / mouse | Controller |
| --- | --- | --- |
| Walk or run | **WASD**, hold **Shift** to run | Left stick, tilt farther to run |
| Orbit | Right drag | Right stick |
| Talk, interact or challenge Willie | **E** | **A** |
| Open the field menu | **Escape** | **Start** |
| Reset Wes outdoors | **R** | **Back** |
| Select and confirm a command | Arrow keys and **Enter**, or click | D-pad and **A** |
| Back out of a command | **Escape** | **B** |
| Graphics settings | **F10** | Press the right stick |

The restored field menu opens with **Escape / Start**, including party management,
**P-star-DA** and item pockets, with original menu sounds, animated transitions
and a full-viewport PDA layout. See [field menus](FIELD_MENUS.md) for controls,
source fidelity and session persistence. Battle's ITEM and POKEMON commands also
use these restored screens,
with queued Potion actions and live per-Pokemon summaries.

### Play a double battle

Approach Rider Willie in the ordinary station scenario and press **E / A**.
Umbreon and Espeon face Zigzagoon and Poochyena. Choose **Fight**, **Pokémon**,
**Item** or **Call**. Select a move and a target for each active Pokémon.
The Pokémon menu shows the active pair. There are no reserves to switch in yet.

Two Potions restore 20 HP each, and Call provisionally improves the selected
Pokémon's accuracy by 10 percentage points up to three times. Move PP,
accuracy, speed, priority, type effectiveness, damage, fainting, and the battle
result are handled by the game rules module. Select **Continue** after victory
or defeat to return outdoors.

Umbreon has Bite, Moonlight, Helping Hand and Quick
Attack; Espeon has Confusion, Reflect, Morning Sun and Swift. Their effects and
audio bind to the actual user/recipients on either side. Healing, ally boosts,
Reflect and Swift's two targets are playable; Quick Attack also draws the caster's
model afterimages. See [starter moves](STARTER_MOVES.md) for behavior,
verification and source-fidelity limits. Moves wait for the target's actual
damage or faint clip to finish, including Zigzagoon's full Confusion reaction. Camera, animation,
and VFX presentation use elapsed time; rendering is not capped at 30 FPS.

During battle, **WASD**, **Q/E**, right mouse drag, Shift, and the wheel control
the free camera. **R** restarts the battle; outdoors **R/Back** resets Wes.

When qualifying a new build, check **Pause → Play**, **Stop → Play** and
physical audio on the target device.

## Outdoor layout and reference scene

The main **Outskirt Stand** uses the Unreal map's outdoor layout. The road
passes west of the battlefield, the pumps sit to the north, and the stand
faces the field from the east. Wes and Willie start near the center. Six posts
mark the exploration perimeter. Crossing it opens the world map.

To adjust the field, arena or exits, stop Play and select **Scene**. Use
**Outliner > Battlefield Layout** for the arena, **Characters** for the field
approach, or **Environment > World Map Exits** for the perimeter points.
Drag X/Z or enter Inspector coordinates.
Changes save independently of Blender exports.

Use **Scene / location → Outskirt Stand (Colosseum reference)** above the editor
viewport to open the original layout, including its opening sequence and interior.
Select **Outskirt Stand** to return to the default. Switching resets the chosen location; select
the **Game** tab and press **Play** to explore it. The shortcut
`./tools/Launch-Colosseum-Outskirt.ps1 -SkipBuild` starts directly in the reference.

## Map and reference interior

Crossing Outskirt Stand's marked exits opens the [Orre map](WORLD_MAP.md).
The Colosseum reference retains its recovered exit edges.
Outskirt Stand is the only selectable destination; A/Enter returns safely while
preserving your party and opening-scene progress.

In the Colosseum reference, walk through the stand doorway to explore its [interior](OUTSKIRT_INTERIOR.md),
with five animated residents and their original dialogue. Face someone nearby
and press E/A to talk; leave through the same doorway.

## Outdoor scene and characters

In **Outskirt Stand**, Play uses [Wes V004](EDITOR_SCENE_MODEL.md#character-review)
in the field and battle. Open **Characters → Wes → Wes Gameplay Mesh** to
inspect the active player. The Colosseum reference keeps the original Wes.
Rebuild starts empty until you place a pawn.

The battle uses cooked Scarlet/Violet Umbreon, Espeon and Poochyena through the
shared native model provider. Zigzagoon is not in Scarlet/Violet, so it remains
a Colosseum glTF stand-in alongside Rider Willie. The native
Scarlet/Violet prefabs also remain in the asset browser.
Umbreon uses its Colosseum-retargeted idle and damage clips, plus the physical
clip specifically for Bite. Its Bite lunge begins with the attacker shot and
resets at the target cut, as recorded in the original comparison. Quick Attack retains
its SV motion and procedural dash. See [Umbreon animations](UMBREON_RETARGET.md).

### Earlier field checks

The provisional scene's v4 configuration owns its recovered collision mesh
selection, train-side blockers, approach sensor, exploration camera framing,
and walking/running speeds. Run
`tools/Verify-Outskirt-Encounter.ps1 -M2Scene` to check walking, running,
four left-stick tilt strengths and their animation blends,
the recovered ramp's leading step and slope, wall blocking, reset, mouse and
gamepad camera orbit, synthetic focus loss/resume, and virtual controller
reconnect in runtime and editor on D3D12 and Vulkan at both aspect ratios. The 2026-09-26 visible D3D12 editor sessions also qualified physical
movement, camera controls, focus recovery, unplug/reconnect, and the editor
Pause/Play, Stop/Play, and Scene/Game transitions; see the manual trace report
under `artifacts/outskirt-m2-manual/` and the [test plan](TEST_PLAN.md).
These checks close the bounded M2 gate for the provisional Outskirt scene.

## Graphics and time of day

Open **Graphics** with **F10** or controller **R3**. Choose a preset or
adjust individual effects. **Apply** saves the selection. **Cancel** discards
pending changes. Texture detail and filtering require a restart. See
[graphics settings](GRAPHICS_SETTINGS.md) for the saved file and each control.

The default is Medium with High textures. An explicit `-GraphicsQuality` on
`tools/Launch-Editor.ps1` or `--quality` on CyberpunkRuntime overrides the
saved effects for one launch. Choose `low`, `medium`, `high` or `ultra`.
The environment variable `CYBERPUNK_GRAPHICS_QUALITY` takes precedence
over the legacy `CYBERPUNK_REFLECTION_QUALITY`. Low drops screen reflections
while retaining temporal reconstruction and environment reflections.

For the earlier step budgets, see the
[reflection measurements](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/agent-work/lighting-foundation/SSR_QUALITY_PERFORMANCE.md).
Use the game's settings guide above for the current controls.

The main scene uses Hybrid visuals and CP rain audio.
It starts dry at noon, with a 120-second day/night cycle and a separate 180-second
weather cycle: rain builds gradually to full strength at 90 seconds, then returns
to dry at 180 seconds. Both repeat during active play and continue across battle
transitions. Pause/focus loss freezes them; Stop/Play restores noon and dry weather.

Use the **Weather [F9]** label in the Game view (or the editor Inspector's
**Weather controls** action in the Scene view) to see the actual sky/rain/sandstorm state. The panel offers
Automatic, Clear, Cloudy, dry Overcast, Light/Medium/Heavy rain and Sandstorm;
choices blend without resetting time or instantly drying the ground. Rain
strength can be held manually.

**Wind speed** changes the prevailing wind
in 2 m/s steps from 0 to 20 m/s. The readout includes gusts. The default
is 12 m/s with an 11-second gust interval. Mist / haze can be switched off for comparison
without removing falling rain, surface impacts, puddles or airborne sandstorm
particles. Time and the day/night cycle have separate controls. Weather remains
live while the panel blocks character movement; F9/Esc/B closes it. Stop/Play
restores the scene defaults.

For fixed dry daylight use `-EnvironmentPreset noon -WeatherPreset clear`.

## Environment and weather presets

Field exploration and battle share the same environment.
Outdoors has clear sky and world lighting, with noon,
dawn, sunset, a moon and stars at night and a looping authoring cycle. Shared
Sun/Moon lighting and shadows ground the scene in
field and battle. Local lamp lights remain off in the recovered scene; the separate
Blender blockout preview has visible
fixtures, local illumination, shared field/battle geometry and authored weather surfaces.
Launch that earlier blockout with `tools/Launch-Outskirt-Blockout.ps1`.

The detailed station preview imports
the accepted four-pump assembly and bar, including yellow signage, pink/blue lights
and selective damaged fixtures. It is the default. `tools/Launch-Outskirt-Station.ps1`
also remains available as an explicit shortcut.
The main station includes the [walkable shop and bar](OUTSKIRT_INTERIOR.md).
Fueling remains outside the playable slice.

The atmospheric sky replaces the recovered sky shells and painted
skyline billboards in both views. The default `-EnvironmentPreset cycle` starts at noon and loops through the full
day/night cycle every 120 seconds of active play, shared between field and battle.
Launch with `-EnvironmentPreset night` to review moonlight,
`-EnvironmentPreset noon` for solar shadows, or `-EnvironmentPreset sunset
-SkyReview` to inspect the horizon.

Layered clouds and weather transitions
use the default `-WeatherPreset cycle` 180-second preview: dry at startup, heaviest rain at 90
seconds, and dry again at 180, with gradual changes throughout. Use `-WeatherPreset clear`,
`cloudy` or `overcast` for fixed conditions; Ctrl+End blends to the next weather
profile (without rain) and Ctrl+Insert freezes/resumes automatic weather. Rain
follows the shared cycle through light, steady and heavy profiles in field and
battle. Fixed overcast defaults to steady rain. Rain builds a wet coating and sparse ground puddles, which dry slowly
after the sky clears. Rain audio follows field/battle transitions and blends under
shelter. Hybrid uses CP rain audio; the retained R7 mix combines [CC0 rain recordings](../content/audio/weather/README.md)
with prepared Colosseum rain textures.

Rain has light, steady and heavy settings with three depth bands
and recorded ground-rain detail over a broader wash.
The default `-RainPreset cycle` follows weather intensity; `light`, `steady` and
`heavy` hold an authored profile while weather strength still varies. Ctrl+Delete
cycles light, medium, heavy and automatic weather with four-second blends; named rain
choices set both sky and rain strength. The F9 panel's Overcast choice is dry.
Pause/focus loss freezes the cycle; field/battle transitions retain its phase.
See the 180-second rain cycle.

Restart the host
after changing preset files or rebuilding its plugin. Surface-linked splashes
and puddle impacts now pass native and performance
qualification. Local roof and drip sounds
now follow the active camera with bounded voices and shelter fades, preserving
the quieter bed. The Rain Dance weather palette
loads Colosseum's three streak and three splash textures, textured mist and glow
from VFXLibrary. Ground splatter, contact spray and independent drifting mist
strengthen gradually through the shared cycle. Source artwork uses authored,
scene-aware weather motion; the original activation pulses remain reserved for
Rain Dance casting. Human visual reference comparison remains open.

The R7 depth/audio pass replaces
prominent flat mist/splash silhouettes with sampled 3D density, world-oriented
crowns and ballistic droplets. Light uses the selected softened D patter, medium
uses original D, and heavy uses the accepted varied texture treatment of all
seven sound components. Heavy authoring avoids replaying the move's short cue.
See the R7 implementation and checks.

## Opening scene and asset browsing

The Colosseum launcher includes the [Outskirt truck departure and dialogue scene](NARRATIVE.md),
with editable scene cues and an engine-owned sequence player.
The project descriptor gives Phlosion Editor a `PokemonCyberpunk` identity, and
the Game view uses this repository's `CyberpunkEditorPlugin`. Its scene and
battle code belong to the game. The checkout includes selected audio.
[Asset Browser thumbnails](ASSET_BROWSER.md#local-thumbnails) are local renders.
The prepared game packages are private and require a separate restore.

The **Asset Browser** groups the starter moves under **Battle VFX** and the
recovered cast under **Models / Colosseum**. Filter by category or search by
name or ID. Select an asset and click **Preview** to open it in the viewport
and use the Inspector's playback controls. See [asset browsing](ASSET_BROWSER.md)
for the available effects and models.

## Asset catalog and editor integration

With the shared catalog mounted, the Asset Browser shows the shared Pokémon
prefabs and this game's regular and shiny Umbreon, Espeon, Poochyena and
Mightyena packages. Select a **Character Prefab** to inspect its model,
animations, lighting and materials. A fresh checkout needs the private catalog
mounted through an ignored local junction. See [Pokémon models](POKEMON_MODELS.md)
for setup and verification.

The layout follows PokemonAutochess's game/engine separation at this project's
current scale. Add `src/game` systems, scene documents, scripts, and asset
publication steps as they become real game features. The
[editor scene model](EDITOR_SCENE_MODEL.md) records the present bridge and
the [test plan](TEST_PLAN.md) separates automatic from manual coverage.

## Project ownership

This Phlosion project and the separate `PokemonCyberpunkUnreal` project
share a layout reference. The [authoring audit](EDITOR_AUTHORING_AUDIT.md)
records how the Unreal interior maps to editable objects in this game.
This repository owns game code, layout policy, editor integration and
game-specific presentation. The reusable engine and VFX services live in
[PhlosionEngine](https://github.com/AdamWentworth/PhlosionEngine).
See the [project boundaries](PROJECT_BOUNDARIES.md).

Source revisions and clean-machine restoration are documented in
[dependency setup](DEPENDENCIES.md). The committed lock supports strict
qualification while preserving sibling checkouts for day-to-day development.

## Repository map

```text
src/game/battle/   Turn rules, encounter lifecycle and move definitions
src/game/battle/presentation/  Battle drawing, camera, arrival and providers
src/game/field/    Exploration, story, interior, party and travel state
src/game/field/presentation/   Field, dialogue, map and menu drawing
src/game/presentation/        Shared message-panel rendering
src/runtime/      Runtime host adapter
src/editor/       Editor host adapter and asset inspector
src/game/vfx/      Battle effect provider using engine/VFXLibrary services
tests/            Rules, field, presentation, asset and lifecycle contracts
tools/            Launch/setup, content publication and capture verification
config/           Game scenes, battle data and asset selections
docs/             Ownership, scene model, and verification
content/phlosion/  Private cooked game content mount
phlosion.project.json  Editor project and startup scene catalog
```

The runtime and editor share `cyberpunk_game`. Build `CyberpunkRuntime` and
`CyberpunkExplorationGuard`; the former `CyberpunkPreviewRuntime` and
`CyberpunkPreviewGuard` build targets and executable filenames remain compatible
for research launchers. Shared development content paths live in
`tools/CyberpunkContent.ps1`.

## Build configuration and prepared assets

The Windows launcher builds the matching Development (`RelWithDebInfo`) editor/plugin,
with optimization, symbols, and assertions enabled. Use `-Configuration Debug`
when you need an unoptimized debugger build. It builds the shared Pokemon model
runtime/preview adapters within Cyberpunk's own build, plus game battle-rules/VFX
adapters.

It attaches the shared private catalog as `content/autochess` and
stages the character material profile and shaders
so the Inspector's Composite view retains authored colors. It stages the plugins,
sets the prepared Outskirt/battle-cast/HUD inputs, including the Colosseum
`menu001` status plate and portrait frame, `menu003` HP/EXP details, and regular portraits
recovered by `PokemonGCAssetResearch/tools/colosseum/recover_poke_faces.py`,
and the reference-glyph font atlas built by
`PokemonGCAssetResearch/tools/colosseum/build_reference_status_font.py`,
and opens **Game** outdoors at 16:9.

Select `-Renderer vulkan`, `-Renderer d3d12` or `-GameAspect '21:9'` as needed. Normal startup uses the pinned
Colosseum runtime package; `-DepotRoot <path>` is an explicit content override
for a relocated prepared package or a research review. Use `-VfxLibraryRoot
<checkout>` to launch with a specific VFXLibrary revision. The Qt picker
uses `-SkipBuild`. To keep a tested build usable during effect development,
copy the matching checkout's `effects` folder to `.phlosion/vfx/<digest>/effects`.
The digest is the lowercase SHA-256 of the installed `CyberpunkBattleVfx.dll`.
An explicit checkout takes precedence over this local copy. Without either,
the launcher uses the shared VFXLibrary checkout. See
[prepared assets](ENVIRONMENT_ASSETS.md).

The launcher builds `PhlosionQtEditor` in the engine's `build` directory.
The game build supplies the exploration runtime and editor plugin.

### Measure startup

Set `PHLOSION_EDITOR_LOAD_TIMINGS=1` to log JSON timings for loading a location
and prewarming the Scene. Location reports separate field session creation,
field presentation, encounter preparation, and the final scene handoff.
Prewarm reports separate world render assets, atmosphere, and encounters.

After building the editor and game plugin, run `tools/Measure-EditorStartup.ps1`
for repeatable hidden Game starts on both renderers. The report records
launcher wall time, first-frame timings, the location and battle preparation
breakdowns, and hashes for the editor, game plugin, and battle VFX plugin.
Pass `-VfxLibraryRoot <checkout>` to use the same effect sources across runs.
The report records the resolved checkout path.
Use `-PhaseCpuTime` to include owning-thread CPU time alongside the wall time
for each battle startup stage when the platform provides it.
Use `-Repetitions 1` for a quick comparison, or `-SerialBattleVfx` to measure
one package loader. `PHLOSION_BATTLE_VFX_SERIAL_PREWARM=1` selects that same
loader for a regular launch.

## Check a renderer

Use a short setup probe to verify a renderer without activating the editor window.

```powershell
.\tools\Launch-Editor.ps1 -Renderer d3d12 -Probe
```

Use `-LegacyEditor` for the ImGui editor in the engine's `build-presentation`
directory. `-SkipBuild` launches from existing binaries in the selected
configuration.

## Build receipts and deployment

Published builds use an ignored `.phlosion/editor-build-RelWithDebInfo.json`
receipt. The launcher verifies source revisions and file hashes before starting
the editor without a local build. Qt packages include the editor's shared
libraries and Windows platform plugin. The launcher points Vulkan at the
package's installed shaders. Stale or modified deployments require a matching
package.

After qualification and commit integration, run
`tools/publish_editor_build.py --output <new-archive.zip>` to package the
qualified Qt and game builds. Install the archive's `engine/` and `game/`
contents in the matching checkouts, with the receipt installed last. The
publisher checks the dependency lock, clean source, and warnings-as-errors
configuration. Existing ImGui receipts remain supported. Use
`--editor-host legacy` to package an ImGui build.

## Battle rules and presentation

The `CyberpunkBattleRules` module runs this temporary four-Pokémon
turn loop and loads `config/scenes/outskirt_willie_battle_rules.json`. The game
presentation reads its versioned plugin state to draw the command and Fight menus
and HP. D3D12 and Vulkan are the current Windows targets. The game-owned
`CyberpunkBattleVfx` module maps the separate scripted preview's impact cue to a
short world-space pulse through the game's versioned VFX provider contract.
It uses PhlosionEngine's `EffectHost` for lifetime and cleanup and its shared
batch submission path. The temporary battle cast,
generated sound and recovered HUD sheet remain separate preview inputs.

The battle code reads the HUD from prepared files. The private HUD PNG is decoded
from `fight_common.fsys/menu_048.gtx` by the research tools and selected with
`PHLOSION_BATTLE_HUD_PNG`. The interactive battle command window instead uses
retail `common.fsys/menu_009` frame slices and font 1 decoded from a verified
retail `Start.dol` through `PHLOSION_BATTLE_COMMAND_FRAME_PNG` and
`PHLOSION_BATTLE_COMMAND_FONT_PNG`. The Fight window extends that frame with
the retail PP/type legend, uses the DOL's narrow font 3 via
`PHLOSION_BATTLE_MOVE_FONT_PNG`, and selects badges from `common.fsys/menu005`
via `PHLOSION_BATTLE_MOVE_TYPE_PNG`; see the research repository's
`docs/colosseum/BATTLE_COMMAND_LAYOUT.md`, `BATTLE_MOVE_LAYOUT.md`, and
`BATTLE_TARGET_MESSAGE_LAYOUT.md` for
provenance and coordinates.

Move narration uses the verified fight message bank's DOL font 0 through
`PHLOSION_BATTLE_MESSAGE_FONT_PNG`, preserves its explicit line break after
"used", and draws a text-sized dark fade at the retail message anchor.
Set `PHLOSION_BATTLE_VFX_PLUGIN` to the absolute
`CyberpunkBattleVfx.dll` path when running the engine's `outskirt-battle`
runtime or editor preview. Omitting it retains the existing sample flash.

## Battle checks

After the [locked build](DEPENDENCIES.md), run the battle contracts in the
same configuration. From the game root, use the following command.

```powershell
ctest --test-dir build -C RelWithDebInfo -R '^CyberpunkBattle(Rules|VfxLifecycle)$' --output-on-failure --no-tests=error
```

For current D3D12 and Vulkan checks, use the [test plan](TEST_PLAN.md).
The game [pins source commits](../dependencies.lock.json). Packaging and
distribution of the private game are separate work.
