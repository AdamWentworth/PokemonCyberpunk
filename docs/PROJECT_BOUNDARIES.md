# Pokémon Cyberpunk project boundaries

[Development guide](README.md) · [Technical decisions](MAINTAINABILITY_ROADMAP.md) · [Roadmap](ROADMAP.md)

The [Phlosion](../README.md) and [Unreal](https://github.com/AdamWentworth/PokemonCyberpunkUnreal)
projects develop the same [game design](design/VISION.md) in separate codebases.
Both are active. The release engine remains undecided.

This repository owns battle rules, exploration state, characters, scenes, game
UI, authored content, editor scene catalogs, and bindings to reusable engine
services. The `src/game/vfx` module binds battle cues and target positions to
PhlosionEngine's effect host and the portable VFXLibrary starter-move packages. Source-game
extraction and reverse-engineering recipes belong to
`PokemonGCAssetResearch`; private extracted payloads are not committed here.

Cyberpunk 2077 rain, lighting/shadow and desert capture research belongs to
`Cyberpunk2077Research`. Its private inputs live outside source repositories in
`D:/Projects/Research/Cyberpunk2077Research/data`. The game consumes hash-pinned prepared
publications and owns Outskirt placement, fixture settings, weather schedules
and vegetation policy. See [environment assets](ENVIRONMENT_ASSETS.md). Normal
environment preparation does not import research tools or read raw captures.

Scarlet/Violet Pokemon import recipes belong to `PokemonSwitchAssetResearch`.
This game's `config/assets/pokemon_model_package.json` selects the published
source-neutral Espeon, Umbreon, Poochyena, and Mightyena package; its native
and cooked payloads remain private. The optional `PokemonModelSupport` adapter
provides source interpretation, character shaders and the offline model cooker.
Those shaders provide source-specific material extensions. The engine owns their
ordinary PBR/sampling/output fragments and assembles them with this game's field
programs; environment lighting changes do not belong in the Pokemon adapter.
Cyberpunk builds its model runtime and preview DLLs directly from that adapter;
neither compilation nor launch requires the Autochess checkout.

PhlosionEngine owns generic platform, camera, input, audio, rendering, editor
host, model data/cooking/animation/rendering, ordinary preview APIs, reusable
effect primitives and submission. Its optional VFXLibrary bridge is enabled by
this game; the library remains independent. This repository owns the Outskirt runtime, `CyberpunkEditorPlugin`,
battle HUD, behavior, and move effects under `src/game/battle`. The engine's
`ModelRenderPlugin` contract and provider are source-neutral. The Pokemon
adapter supplies a source profile; runtime rendering has no editor dependency.

`src/game/battle` and `config/scenes/outskirt_willie_battle_rules.json` own the
interactive battle's rules and prototype data. The game preview loads them
through a versioned plugin API and presents the current battle menu.

The game owns `config/scenes/outskirt_battle_preview.json`, including actor
identities, placements, scales, and idle actions. The game preview
reads that setup through the launcher and renders the recovered models.
Recovered Colosseum cast sources and conversion recipes belong to
`PokemonGCAssetResearch`.

`content/phlosion` is the cooked game-content mount; `content/autochess` is an
ignored local junction to an explicitly configured shared private catalog. Its
legacy name preserves serialized asset IDs; it is not a game-code dependency. `build`,
`artifacts`, and `.phlosion` are generated outputs. The editor setup requires
private model and prepared environment packages but does not commit them.
Raw Cyberpunk 2077 inputs and the Blender source scene are authoring-only needs.

`dependencies.lock.json` records the tested shared-source revisions. See
[dependency setup](DEPENDENCIES.md) for restoration and strict configuration;
normal local development may use newer or modified checkouts explicitly recorded
in the build's dependency revision report.

## Internal game modules

- `battle/BattleSession` owns turn resolution and party battle state without
  rendering or editor dependencies. Move presentation timelines are game policy.
- `battle/MovePresentation` uses named records for move timing, packages, behavior,
  playback and root policy; omitted fields keep their declared defaults.
  `BattleScreen` names the eight internal rules screens and maps them to the
  existing JSON strings. Action kinds, outcomes and hit/success remain separate.
  `presentation/BattleRulesView` decodes one borrowed immutable rules snapshot
  for synchronous animation, camera and effects. The coordinator creates distinct
  before-step and after-step views and fresh camera/draw snapshots. Views borrow local
  documents; callbacks stay synchronous. Completion deferrals retain the existing
  after-step action snapshot. HUD and provider boundaries retain JSON.
- `field/FieldMenu` and `field/WorldMapTravel` own field UI/session rules, using
  engine navigation and math primitives.
- `field/ExplorationSession` coordinates field movement, story, interior,
  travel and party state. `ExplorationPresentation` draws that state.
  `ExplorationScene` loads production scene/collision definitions and camera
  defaults; `ExplorationCourse` retains public course/replay fixtures and the
  legacy isolated Outskirt course. Both hosts pass production scene definitions
  while the string constructor remains available to older callers and guards.
  The tick delegates interior modal, travel, story and menu in that order before
  movement, preserving their separate clock/audio and input-release behavior.
- `field/presentation/FieldUiResources` owns recovered UI entries per field
  session or battle-menu presentation, keyed by the current root path. Optional
  dialogue/choice/map assets validate lazily; failures remain retryable and
  recreated sessions validate again. `FieldUiCanvas` shares source-specific
  glyph/sprite/layout rules. `DialogueOverlay`, `WorldMapOverlay` and
  `FieldMenuOverlay` provide separate views. Field and battle retain one shared
  menu/summary implementation and their existing authoritative party owners.
- `battle/presentation/BattlePresentation` coordinates battle presentation. `BattlePluginResources`
  owns its model/rules DLLs and contexts, including failed initialization; it
  destroys contexts before unloading their code. The VFX provider has its own
  existing lifetime owner. These are game integration details, not engine rules.
- `battle/presentation/BattleAssets` prepares the field and cast, validates model
  paths and animation windows, resolves GLB clips and camera/arrival attachments,
  and retains native identities, durations and camera provenance. The construction
  boundary snapshots launcher inputs through `BattleConstructionInputs`; audio,
  UI and arrival retain their specialized owners. Prepared consumers die before
  their providers.
- `battle/presentation/BattleAnimation` selects clips, captures executed-action
  reactions and samples actors, camera targets and Quick Attack trails. It owns
  durable cast/trail/stand-in poses and consumes named presentation, battle,
  rules and action clocks. Completion requirements return to the coordinator;
  rules stepping, shot selection, rendering and provider loading stay outside it.
- `battle/presentation/BattleCameraDirector` owns recovered camera profiles, shot selection,
  random state, idle/move clocks and target following. It uses engine camera
  primitives and a synchronous view of actors; callbacks borrow `BattleAnimation`
  for model sampling and animation cutoffs. The director neither loads models nor draws.
  Free-camera navigation and arrival presentation retain their existing owners.
- `battle/presentation/BattleAudio` owns preloaded move cues, their fixed-step
  schedule, mixer/output and peak reporting. Arrival borrows its mixer for
  synchronous opening/recall cues. The coordinator preserves each stop, queued
  cue clear and mixer reset at its existing lifecycle boundary.
- `battle/presentation/BattleDisplay` owns healing interpolation and named HUD
  paths. It creates a display copy of rules state; authoritative HP stays in
  `BattleSession`. Its `BattleUiAssets` owns the named overlay inputs and lazy
  font cache for that presentation; shared layout/hit-test and message-panel
  policy remain in their existing game modules. `BattleMoveEffects` binds prepared actors, animated targets
  and cached cameras to effect/audio origins synchronously. The existing
  `BattleVfxPlugin` remains the provider owner.
- `src/runtime` and `src/editor` adapters share these sessions and presentations. Engine
  editor input contracts are reusable host services, not game semantics.
- `battle/BattleEncounter` owns the preloaded battle, its active clock, encounter
  count and outcome, and field/battle party transfer. Both hosts consume its
  transition signal to reset their presentation clocks. Hosts retain window,
  input, rendering and editor lifecycle responsibilities.

`tools/CyberpunkContent.ps1` maps private content roots to the shared environment
contract for the editor launcher and encounter verifier. Those entry points own
validation, staging, capture overrides and environment restoration. The default
Colosseum root is the game's pinned `.phlosion/colosseum-runtime/v1` package,
not the research depot. Its 39 selected files are published under the game's
data folder; source binaries and reference screenshots are verified offline by
`Verify-Colosseum-Sources.ps1`. Normal startup checks prepared-file hashes.

Battle and field frame operations now name their preserved ordering. The shared
Pokemon catalog, FieldMenus and BattlePreview remain independently configured
prepared inputs; the launcher still stages plugins and binds their runtime paths.
Other specialized research verifiers
still name their private reference inputs explicitly.
The documented temporary
`fixture/scene` identity also remains until authored scene publication replaces
the preview. New features should extend the existing smaller modules or extract
a cohesive responsibility from those coordinators. File splitting alone does
not remove shared-state coupling. These are game-side debts; none requires moving
Pokemon policy into the engine or depending on another game checkout.


## Transparent shader families

The game declares its falling-rain modes and program paths in
config/render/transparent_families.json. cmake/ComposeRainFamily.cmake composes
their shader fragments independently of the character/surface profile.
PhlosionEngine owns the versioned family interface, compiler dependencies,
pipeline routing, shared display helpers and caches. PokemonModelSupport
continues to own character-specific interpretation and shaders.
