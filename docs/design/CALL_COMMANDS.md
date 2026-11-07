# Defensive Call commands

Call opens Dodge, Block, Focus and Back. Opening or cancelling the menu costs
nothing. Confirming any command consumes that Pokemon's action, uses no PP and
does not occupy or change a move slot. Dodge and Block last until the end of that
turn and clear on reset, abort and battle result. Focus is always available
to an acting Pokemon, including the current non-Shadow party.

## Prototype rules

These are the current prototype formulas. Timing and balance can change as
the [battle design](VISION.md#double-battles) develops.

## Dodge

Dodge has priority 0 and follows the existing Speed ordering. It activates when
its own action resolves, not when selected. Faster attacks or priority attacks
that arrive before activation receive no benefit from Dodge.

BattleCall.h linearly interpolates this curve:

| Defender Speed / attacker Speed | Dodge chance |
| --- | --- |
| <= 1.0 | 0% |
| 1.1 | 15% |
| 1.25 | 25% |
| 1.5 | 40% |
| 2.0 | 60% |
| 2.5 | 75% |
| >= 4.0 | 90% |

The sampled regions come from the design docs. Piecewise interpolation and
reaching the cap at 4x are this prototype's choices. Existing ordinary hit chance
is multiplied by (1 - DodgeChance); 70% accuracy and 30% evasion yield 49%.
Guaranteed-hit moves bypass both ordinary accuracy and Dodge. Swift is explicitly
marked always_hits in move data; multi-target behavior alone never means
guaranteed accuracy. Existing attack RNG is reused, so UI reads and menu visits
do not consume randomness. A miss is credited to Dodge only if that same roll
would have hit without Dodge.

## Block

Block uses priority +4 so slow bulky Pokemon can brace before ordinary attacks
and the currently supported +1 priority moves. It still enters the same ordered
action queue and activates only on resolution. An attack with higher priority
can land before it; changing or adding future priority mechanics requires
rechecking this choice. Normal-priority Block was rejected for this prototype
because it would let fast attackers hit slow defenders before they could guard.

Reduction is clamp(defense / (defense + offense), 0.20, 0.90).
Physical uses effective Defense vs effective Attack, including supported stat
stages; special uses Sp. Def vs Sp. Atk. Equal stats give 50%; 4:1 gives 80%;
1:4 gives 20%; extreme advantage caps at 90%. The 20% floor and exact ratio
equation are prototype choices consistent with the design's approximate 20-90%
range. Type effectiveness, immunity, spread scaling and Reflect remain intact.
Block multiplies the resulting attack damage and never converts a positive,
non-immune hit to zero. It does not prevent non-damaging status effects.

## Focus

Both starters can use Focus. Focus now raises the user's accuracy by one stage at normal priority.
It activates through the same Call narration/result schedule, not on selection.
The stage persists across turns, caps at +6, and resets with a new battle.
At the cap the command stays selectable and consumes the action, reporting
that accuracy cannot go higher. It never grants a Dodge or Block stance.

Accuracy uses the standard stage multiplier (3 + stage)/3 for nonnegative
stages, or 3/(3 - stage) for negative stages, bounded to -6..+6. This replaces
the old unused flat ten-percentage-point approximation. For example a 70%
move becomes approximately 93.3% at +1, before the opponent's active Dodge.
Certain-hit moves continue to bypass accuracy and Dodge.

The XD instruction manual confirms Call can raise accuracy; its other uses
include waking sleepers and calming Reverse Mode. Those status systems do
not exist in the current slice. This is the requested accuracy behavior,
not a claim that XD's complete Call/status system has been ported.
Reference: https://pkproject.net/juegos/manual/manual-GC-Pokemon-XD-Tempestad-Oscura-EN.pdf
The conventional stage ratios are also represented in pret/pokeemerald's
src/battle_script_commands.c accuracy table.

## Feedback and scope

The HUD shows active defensive Calls and reports a Dodge-caused miss separately
from normal inaccuracy. Block events report damage prevented. Structured
defense_events are per-action snapshots for presentation; they never decide
combat. Existing trainer announcement/response staging is retained.

For now these commands use the shared Call staging and existing HUD/text feedback.
Active-state and outcome feedback is currently HUD/text; animation polish can
consume these events later without rewriting the equations or turn scheduler.
Shadow/Hyper and sleep handling, additional Call commands and general AI defensive
selection remain outside this slice of work.

See the [battle session tests](../../tests/battle/BattleSessionTests.cpp) for examples.
