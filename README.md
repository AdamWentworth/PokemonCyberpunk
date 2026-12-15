<p align="center">
  <a href="docs/BRANDING.md"><img src="docs/assets/branding/pokemon-cyberpunk-lockup.png" alt="Pokémon Cyberpunk — a sunset over Orre and a neon highway inside a violet-lit Poké Ball" width="720"></a>
</p>

<h1 align="center">Pokémon Cyberpunk</h1>

<p align="center">
  A turn-based fan RPG reimagining <em>Pokémon Colosseum</em> in the deserts of Orre.<br>
  Play as Wes and take on Rider Willie with Espeon and Umbreon.
</p>

<p align="center">
  <img src="https://img.shields.io/badge/PC-Prototype-FFB644?labelColor=101217" alt="PC prototype">
  <img src="https://img.shields.io/badge/Battles-2_on_2-B152FF?labelColor=101217" alt="Two-on-two battles">
  <a href="https://github.com/AdamWentworth/PhlosionEngine"><img src="https://img.shields.io/badge/Phlosion-C%2B%2B20-19D7E7?labelColor=101217" alt="Phlosion Engine in C++20"></a>
</p>

<p align="center">
  <a href="#outskirt-stand">Outskirt Stand</a> ·
  <a href="#double-battles">Double Battles</a> ·
  <a href="docs/design/VISION.md">Game Design</a> ·
  <a href="#source-tour">Source Tour</a> ·
  <a href="#start-with-a-prepared-checkout">Setup</a>
</p>

## Outskirt Stand

[![Wes faces the glowing Outskirt Stand sign and Rider Willie in the rain, with pink and blue fuel pumps to the left.](docs/assets/station/forecourt-in-the-rain.png)](docs/assets/station/forecourt-in-the-rain.png)

The old gas station has a second life as a roadside bar. Talk to the regulars, browse the shop and step back outside to challenge Rider Willie. He’s brought Zigzagoon and Poochyena.

[![The bartender asks Wes, “You’re a long way from the usual stops. First time in here?”](docs/assets/station/first-visit.png)](docs/assets/station/first-visit.png)

*The Phlosion prototype covers one location. After the battle, you’re back outside the bar.*

## Double Battles

[![Helping Hand is highlighted in Umbreon’s move menu. Espeon and Umbreon face Zigzagoon and Poochyena outside the station.](docs/assets/station/helping-hand.png)](docs/assets/station/helping-hand.png)

**Hit both opponents or take one out first?** Umbreon’s Helping Hand boosts the damage of Espeon’s next attack by 50% this turn. Here’s what happened in [two openings against Willie](docs/design/VISION.md#one-turn-against-willie), starting with Espeon at 78 HP.

- **Swift** hits both opponents. Both hit back, leaving Espeon at **26 HP**.
- **Confusion** knocks out Zigzagoon before it can attack. Only Poochyena hits back, leaving Espeon at **44 HP**.

The **Call** menu gives each partner three more choices. Dodge uses Speed for a chance to evade a hit, Block reduces incoming damage and Focus improves accuracy. Each costs one action and leaves the four move slots available for attacks and support.

[Starter moves](docs/STARTER_MOVES.md) · [How Calls work](docs/design/CALL_COMMANDS.md) · [Controls](docs/PROJECT_GUIDE.md#play-controls)

### The choice to stay Shadow

What if a Shadow Pokémon could grow stronger and evolve while staying Shadow? The [planned progression system](docs/design/VISION.md#the-choice-to-stay-shadow) would let players keep a signature Shadow move or purify their partner to open up more training options. This choice is still in design.

## Source tour

This repository contains the [Phlosion Engine](https://github.com/AdamWentworth/PhlosionEngine) implementation of Pokémon Cyberpunk. A parallel [Unreal Engine 5 implementation](https://github.com/AdamWentworth/PokemonCyberpunkUnreal) is also in development.

| Question | Code | Tests |
| --- | --- | --- |
| Can Helping Hand arrive too late? | [Turn order and actions](src/game/battle/BattleSession.cpp) | [Starter moves](tests/battle/StarterMoveTests.cpp) |
| What happens when you choose Block? | [Dodge, Block and Focus](src/game/battle/BattleCall.h) | [Battle session](tests/battle/BattleSessionTests.cpp) |
| How do edits to the station reach the player? | [Layout editor](src/editor/StationLayoutEditor.cpp) and [field actors](src/game/field/StationActorRuntime.cpp) | [Saved layouts](tests/field/TestStationLayout.cpp) |

In Phlosion’s Qt editor, a designer can pick a single drink behind glass or move a stocked freezer with all 132 of its attachments. [Can Wes still get through the door?](docs/OUTSKIRT_CASE_STUDY.md) A replay of the same walk tested four placements on Direct3D 12 and Vulkan.

[Game and engine responsibilities](docs/PROJECT_BOUNDARIES.md) · [Test plan](docs/TEST_PLAN.md) · [Graphics settings](docs/GRAPHICS_SETTINGS.md)

## Start with a prepared checkout

> **Building the game requires private access** to PokemonModelSupport and VFXLibrary. Playing requires the [private game assets](docs/ENVIRONMENT_ASSETS.md#restore-the-game). [See what this snapshot includes](docs/DEPENDENCIES.md#what-this-source-snapshot-includes). Anyone can try the editor with the [public Phlosion sample](https://github.com/AdamWentworth/PhlosionEngine#run-the-public-sample).

Set up the [pinned dependencies and Qt editor](docs/DEPENDENCIES.md). From the game root on Windows, restore the assets and launch the editor.

```powershell
py -3.13 tools/game_assets.py restore
.\tools\Launch-Editor.ps1 -OpenSceneView
```

Select **Outskirt Stand** under **Scene / location**, choose the encounter scenario and press **Play Game**. Click the viewport, move with **WASD** and press **E** to talk or challenge Willie. [The project guide](docs/PROJECT_GUIDE.md) covers controllers, Walkthrough mode and the separate reference and Rebuild scenes.

To check existing files without changing them, run `py -3.13 tools/game_assets.py verify`.

## Scope and credits

Pokémon Cyberpunk is a non-commercial fan project unaffiliated with Nintendo, Game Freak, Creatures Inc. and The Pokémon Company. Pokémon names, characters and third-party artwork belong to their respective owners.

The gameplay images come from the Phlosion build with the weather and graphics shortcuts hidden. [The station case study](docs/OUTSKIRT_CASE_STUDY.md#capture-notes) documents the separate editor trials.

[Visual identity](docs/BRANDING.md) · [Recording credits](content/audio/weather/README.md) · [Asset management](docs/ENVIRONMENT_ASSETS.md)
