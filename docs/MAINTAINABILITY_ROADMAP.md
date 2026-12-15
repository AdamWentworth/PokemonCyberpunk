# How to change the game without changing the engine

[Development guide](README.md) · [Project boundaries](PROJECT_BOUNDARIES.md) · [Next milestones](ROADMAP.md)

## Decisions already in use

| Change | Owner | Reason |
| --- | --- | --- |
| Order a turn, apply damage or resolve a defensive Call | [Battle session](../src/game/battle/BattleSession.cpp) and [Call rules](../src/game/battle/BattleCall.h) | A menu redraw or camera cut must leave the outcome and random sequence alone. |
| Show the turn | [Battle presentation](../src/game/battle/presentation) and [move timing](../src/game/battle/MovePresentation.h) | Animation, camera, effects and sound follow the action. Keep their start times, recipients and completion conditions explicit. |
| Save an edit or update a resident | [Station layout](../src/game/field/StationLayout.cpp) and [actor runtime](../src/game/field/StationActorRuntime.cpp) | Stable identities let a saved placement survive list reordering and let a designer address one child of a fixture. |
| Expose game tools in Qt | [Editor plugin](../src/editor/CyberpunkEditorPlugin.cpp) | The editor host supplies common controls. The game defines what a station, encounter or move means. |
| Change shared rendering or input | [Phlosion Engine](https://github.com/AdamWentworth/PhlosionEngine) | Engine changes must also work for the other games and public samples. |

The earlier refactor separated asset preparation, camera timing, animation playback, battle sequencing and field menus. Keep data next to the code responsible for it. Use names that describe the role, time unit or coordinate space. A change to a recovered rule or a timing fit needs its own comparison, even when the surrounding code is being simplified.

## What remains

The [dependency lock](../dependencies.lock.json), [environment releases](../config/assets/environment_packages.json) and [game asset catalog](../config/assets/asset_catalog.json) now cover different parts of setup. When introducing a new character or scene, check all three. Preserve existing project and scene identities until every consumer can read a replacement.

For a change that spans modules, start with a small rules or data test, replay it in the affected hosts and check the visible result. The [test plan](TEST_PLAN.md) names the checks that need private content or a graphics device.
