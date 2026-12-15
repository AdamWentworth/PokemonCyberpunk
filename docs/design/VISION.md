# Pokémon Cyberpunk design direction

[Game overview](../../README.md) · [Visual identity](../BRANDING.md) · [Call commands](CALL_COMMANDS.md)

Pokémon Cyberpunk reimagines *Pokémon Colosseum* as a turn-based RPG in Orre.
The same game is in development with [Phlosion Engine](https://github.com/AdamWentworth/PhlosionEngine)
and [Unreal Engine 5](https://github.com/AdamWentworth/PokemonCyberpunkUnreal).
The two builds can test different ideas at different times. The choice of
release engine remains open.

## Outskirt Stand today

In the Phlosion prototype, Wes can explore the station, meet its residents,
challenge Rider Willie with Espeon and Umbreon, and return to the field.
Sunlight picks out the worn paint and bare pipes by day. At night the signs
and canopy lights reflect off the wet road. The weather changes the feel of
the scene. Whether it should also affect battles is still open.

## Double Battles

### One turn against Willie

Willie sends out Zigzagoon (52 HP) and Poochyena (55 HP). Wes leads with
Umbreon (92 HP) and Espeon (78 HP). Here’s how much HP each has left at
the start of turn two. Umbreon took no damage in these four openings.

| Umbreon’s action | Espeon’s action | Zigzagoon HP | Poochyena HP | Espeon HP |
| --- | --- | ---: | ---: | ---: |
| Block | Swift | 35 | 37 | 26 |
| Helping Hand | Swift | 26 | 28 | 26 |
| Helping Hand | Confusion on Zigzagoon | 0 | 55 | 44 |
| Bite on Zigzagoon | Swift | 0 | 37 | 44 |

**Why the target matters.** Zigzagoon’s Headbutt costs Espeon 18 HP.
Knocking Zigzagoon out before it acts saves those 18 HP. Poochyena is a
Dark type, so Confusion has no effect on it, even with Helping Hand.

**Why the order matters.** Espeon is faster than Umbreon, but Helping Hand
has priority. It boosts Swift’s damage by 50%. Swift deals half damage per
target when it hits both opponents. In the last row, Espeon moves first.
Its Swift leaves Zigzagoon with exactly the 35 HP that Umbreon’s Bite takes away.

These examples use the [current encounter](../../config/scenes/outskirt_willie_battle_rules.json)
with a fresh battle for each pair of commands. Each run starts at full HP
with the default opponent choices. Changes to stats, move timing or opponent
decisions can change these outcomes.

[Starter moves](../STARTER_MOVES.md) · [Turn resolution](../../src/game/battle/BattleSession.cpp) · [Move tests](../../tests/battle/StarterMoveTests.cpp)

### Calling a partner

[Call](CALL_COMMANDS.md) gives each partner three options alongside its four
moves. Dodge rewards Speed, Block rewards the relevant defensive stat, and
Focus raises accuracy by one stage. Each uses the Pokémon’s action for the turn.

## Longer-term design

Familiar places and encounters anchor an expanded story. The world map will
link individual destinations first. Continuous roads between them are a
possible later addition.

Core combat retains four move slots, PP, type matchups and ordered turns.
The intended modernization includes a physical/special split, Fairy and selected
modern updates. Generations I-III form the roster base, with selected later
evolutions of those species. Mega Evolution, Dynamax and Terastalization are
excluded.

### The choice to stay Shadow

Players could keep a Pokémon in its Shadow form as a long-term partner.
It could level up, evolve and open its Heart Gauge in that form. An assigned Shadow move would take the first of its four
slots. That move would provide neutral coverage against non-Shadow opponents.
Reduced damage against Shadow targets remains a balance question.

Staying Shadow would limit what a Pokémon could learn from TMs and tutors.
Purification would trade Shadow capabilities for customization and stability.
An optional late-game return to Shadow could extend to the starters.

Hyper Mode would trade offensive power for instability. Focus could end or
suppress it and advance the Heart Gauge. The triggers, healing restrictions
and tuning still need prototyping. Today Focus only changes accuracy.

## Implementation boundaries

Game rules live in this repository. Phlosion Engine provides reusable
rendering, input and effects services. The Phlosion version deliberately
departs from *Colosseum* in places, including defensive Calls, simultaneous
group effects, Hybrid weather and the transition straight into fainting
when a hit knocks a Pokémon out.
