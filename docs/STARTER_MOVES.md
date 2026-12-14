# Starter move presentation

Umbreon has Bite, Moonlight, Helping Hand and Quick Attack. Espeon has Confusion,
Reflect, Morning Sun and Swift. `MovePresentation.h` owns their stable identities,
phase packages and timing. The same identity works on either side with any cast
model; species names do not select effects. An optional config `id` separates a
move's identity from its display name.

Moonlight and Morning Sun restore half maximum HP, capped at full HP, under the
prototype's clear-weather rules. Helping Hand boosts the ally's next damaging
action by 1.5 this turn; it fails if there is no living ally or that ally already
acted. Reflect protects the side for five turn ends, reducing physical damage
to two thirds with two living allies or one half with one. Swift hits both living
opponents, bypasses accuracy, and applies the Gen III half-damage spread modifier
when both targets are present. The existing prototype damage formula and limited
type chart remain in use; this is not a full Gen III battle-mechanics engine.
The spread/Reflect multipliers follow the
[pret damage routine](https://github.com/pret/pokeemerald/blob/master/src/pokemon.c#L3159),
adapted to this game's existing rounding and physical/special categories.

Support actions auto-select self/side/ally, consume PP, report success or failure,
and only play recipient effects on success. Healing and buffs cause no damage
reaction. Swift resolves both targets once and plays recipient effects at both
placements with one audio cue. The action waits for the longest actual reaction
or faint animation. Reflect refresh attempts fail while the shield is active.

Healing queues its HP gain at recipient-phase start, then applies it once at
action tick 178 (Moonlight) or 264 (Morning Sun). These are 60 Hz boundaries
after the source packages' first recovery particles at 1884 ms and 3317 ms,
respectively. The HUD and recovery message stay unchanged through the opening;
reset/abort clears the pending gain. Full-HP failure still spends PP without VFX.
After that cue, the displayed HP and bar count up together over one second.
Authoritative HP changes once; rendering samples the display continuously at
any frame rate. Subsequent damage cancels the old healing display.

Reflect draws half-scale barriers around both living allies, centered vertically
using the source shield's bounds and each actor's focus height. Rules and audio
remain side-wide. Reflect and Swift's recipient shots frame both recipients.
Swift samples each animated camera anchor (including recoil/root movement) and
follows their equally weighted mean with a time-based low-pass filter: horizontal
time constant 0.25 seconds, vertical 0.45 seconds with 35% vertical excursion.
The camera still fits both current actor spheres when the focus lags. Its viewing
side stays fixed throughout the reaction, without amplifying Zigzagoon's bounce.
These group shots remain an intentional Cyberpunk adaptation: retail presents
recipients sequentially, while this game preserves simultaneous group effects.

The six additions use the accepted standalone VFXLibrary phases. Special-only
packages occupy the recipient phase; Helping Hand and Swift use caster then
recipient phases. Package durations and audio offsets are preserved. These new
phase offsets remain game choreography. Individual subjects now use the shared
recovered controller with per-sequence flags and model templates; see
camera generalization for source evidence,
the retained group policy and qualification limits.
Swift's standalone source anchor (-2.70, 0.60, 0) and damage anchor (0, 0.55, 0)
are removed at the game binding, then its +X travel axis is oriented from the
caster toward the actual recipients. The accepted package data remain unchanged.

Quick Attack's impact package includes depth-tested gradient streaks. Its attack
uses the actual caster's animated model with four translucent historical samples,
spaced at 1/30 second. The game sets the dash distance, spacing and fade.
The September 2026 review left native afterimage transforms and ages unresolved.
The Quick Attack package in the private VFXLibrary dependency
contains no attacker model. The animation-only Attack
package now carries the original disc-derived 2,154 ms dry sound at attack tick
64. Its two external-key groups are not retail-timing resolved; their recovered
preview mix is retained without substituting another move's sound.

Quick Attack slows every caster's body playback to 0.75 of its binding rate;
shorter clips stretch further to last through impact. Sound and copies start at
tick 64, the default recipient cut is 176, and damage/VFX occur at 196. Umbreon
uses its complete Colosseum Physical clip from ticks 32 through 245, with native
root travel and matching historical trail poses. Its clip-owned cutoff hides
the source impact contortion by switching at 168; recovery stays off camera.
The procedural dash is omitted for this root-motion binding. Other casters'
travel rises through the default cut and returns before impact. Both movement
and camera selection sample elapsed presentation time, including fractional ticks.

While an effect is active, battle rendering retains the arena color and starts
a fresh depth layer for Pokemon and effects. The floor therefore cannot clip
effects; Pokemon still occlude particles whose source materials enable depth.
This composition policy also excludes other arena geometry from that depth layer.

The simulation uses the existing 60 Hz clock. Rendering samples fractional
elapsed time, including VFX and historical poses; no 30 FPS cap is introduced.
Model rendering ABI 3 adds generic tint/translucency/unlit options and bounded
pose slots. The provider retains a distinct skin palette for each same-frame
pose; glTF trails also own separate palettes. Rebuild/stage the engine, game and
provider together. Encounter VFX/audio are prewarmed once per participating
identity; per-frame colors do not allocate new textures.

## Verification

`CyberpunkStarterMoveTests` covers the shipped roster, every new move on all four
slots, targeting, PP, healing failures, no-ally failure, Helping Hand consumption,
Reflect reduction/expiry/reset, Swift accuracy/spread and trail time sampling.
The VFX lifecycle test loads, renders, expires and rejects absent phases for all
registered packages. The game's `CyberpunkPortableStarter` contracts cover real package geometry,
TEV/intensity modes, relocation, mesh pivots and depth-tested line fringes.

`tools/Verify-Starter-Moves.ps1 -Configuration RelWithDebInfo` reads the
[fixture list](../tools/starter_move_fixtures.py). Each case produces eight
Windows captures across D3D12 and Vulkan, standalone and Qt, at 16:9 and
21:9. Fixtures copy the shipped definitions into controlled high-HP encounters.
Use `-OnlyCase swift-targets` or `-OnlyCase zigzagoon-tackle-hit` for focused
impact checks. Use `-OutputRoot` to keep independent reports and
`-VfxLibraryRoot` to select the locked effect checkout.

Swift and Tackle use fixed clear reference lighting for their gold-color
checks unless a world environment or weather override is present. The
[storm review](TEST_PLAN.md#sandstorm-battle-effect-visibility-2026-11-06)
uses separate color checks because the dust affects the same pixels.
Replay fixture delays are one less than the captured action tick.
The shared move sequence starts Espeon's Swift attack at tick 154,
applies damage at 244 and starts recoil at 259. Check the target
flashes at 274.

On 12 December 2026, all 48 captures passed for Zigzagoon's wind-up,
both Tackle impacts, Swift's caster, the start of recoil and the two
Swift targets. Each of the 24 Qt images matched its standalone image
byte for byte. This run covered those six cases only.

`tools/verify_starter_moves.py artifacts/starter-moves` checks phase populations,
success/targets, before/cue/after healing HP, paired camera centering/frustum fits,
clocks, effect-colored pixels and the existing image limits
(MAE <= 1 byte; differing channels > 8 <= 5%). Inspect the images as well;
afterimage-state counts and broad pixel masks alone do not establish retail
afterimage parity. Private screenshots remain under ignored `artifacts`.

`Verify-Battle-Camera-Time.ps1 -Case starter -Moves moonlight,morning-sun,reflect,helping-hand,swift,quick-attack -Rates 15,60,240 -SourceTicks 92,180,260`
compares native rule/camera/effect/trail state at equal elapsed time. This probe
suppresses drawing; it complements the visual matrix. Run GPU capture jobs
sequentially on this machine: concurrent API jobs triggered an NVIDIA OpenGL
driver fast-fail and an invalid Vulkan readback during qualification.

Historical Bite/Confusion and menu/camera replays use
`tests/fixtures/legacy_battle_rules.json`. Its former generic Swift/Quick Attack
placeholders have explicit fixture identities. This freezes their old timing
and menu order without introducing a legacy switch into production rules.
