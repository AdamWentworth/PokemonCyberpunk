# Developing Pokémon Cyberpunk

[Game overview](../README.md) · [Design direction](design/VISION.md) · [Roadmap](ROADMAP.md) · [Test plan](TEST_PLAN.md)

This is the Phlosion implementation. The playable route starts at Outskirt Stand, follows Wes into a Double Battle and returns to the field. The [project guide](PROJECT_GUIDE.md) covers the playable controls and the differences between the main station, the Colosseum reference and the Rebuild workspace.

## Start with a task

| Goal | Where to begin | How to check it |
| --- | --- | --- |
| Read the project without installing it | [Architecture and ownership](PROJECT_BOUNDARIES.md) and [game design](design/VISION.md) | Follow [one turn against Willie](design/VISION.md#one-turn-against-willie) into the [battle session](../src/game/battle/BattleSession.cpp). |
| Build the game and its editor plugin | [Source dependencies](DEPENDENCIES.md) and [asset restoration](ENVIRONMENT_ASSETS.md#restore-the-game) | Choose [portable or prepared tests](TEST_PLAN.md#current-windows-checks) before configuring CMake. |
| Change the room | [Scene editing](EDITOR_SCENE_MODEL.md), [interior](OUTSKIRT_INTERIOR.md) and [asset browser](ASSET_BROWSER.md) | Reopen the edit, check it in Play and [walk through the doorway](OUTSKIRT_CASE_STUDY.md#check-the-doorway-in-play). |
| Change a battle | [Starter moves](STARTER_MOVES.md) and [Call commands](design/CALL_COMMANDS.md) | [Compare the same turn in both hosts](TEST_PLAN.md#compare-a-turn-in-play-with-the-standalone-game). |
| Work on characters | [Pokémon models](POKEMON_MODELS.md), [Espeon](ESPEON_RETARGET.md), [Umbreon](UMBREON_RETARGET.md) and [Wes](WES_DETAIL.md) | Check scale, contact, animation and the [hair replay](TEST_PLAN.md#hair-contact-replay). |
| Investigate a slow frame | [Graphics settings](GRAPHICS_SETTINGS.md) and [rendering priorities](VERTICAL_SLICE_RENDERING_ROADMAP.md) | [Measure the same route](TEST_PLAN.md#check-frame-pacing-at-the-freezer-and-market-island) and separate CPU work, GPU time and waits. |

## Decisions and evidence

The [maintainability guide](MAINTAINABILITY_ROADMAP.md) explains how gameplay, presentation, tools and assets fit together. The [manual authoring audit](EDITOR_AUTHORING_AUDIT.md) records what designers can do today. The [freezer trial](OUTSKIRT_CASE_STUDY.md) and [rain profiling report](RAIN_CPU_PERFORMANCE.md) record individual experiments with their limits.

The [field menus](FIELD_MENUS.md), [map](WORLD_MAP.md) and [reference narrative](NARRATIVE.md) describe separate parts of the game. The [preview checks](PREVIEW_QUALIFICATION.md) cover renderer and character comparisons. Use the [visual identity guide](BRANDING.md) for the logo and [recording credits](../content/audio/weather/README.md) for the distributed weather audio.

Published packages come from a separate asset depot. Raw captures, source artwork, private testing records and local authoring files stay with their owners. The [asset catalog](../config/assets/asset_catalog.json) records the inputs the game needs.
