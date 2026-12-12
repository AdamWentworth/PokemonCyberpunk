# Colosseum field menus

In the Outskirt field, press **Escape** or controller **Start** to open the
restored Pokemon / P-star-DA / Items / Exit menu. Use **arrows, D-pad or left
stick**, **Enter/A** to confirm, and **Escape/B** to go back. **Left/right or
LB/RB** changes item pockets. Start also selects a connected controller; Tab
retains the engine's controller-selection shortcut. The menu freezes field
movement, animations and camera input; closing it requires held controls to
return to neutral before gameplay resumes.

The initial P-star-DA shows Snag List, WES's e-mail and Cancel. Its trainer card
uses `config/scenes/outskirt_field_menu.json`. Snag/email lists are empty because
the prototype has no campaign records. Strategy Memo is not unlocked in the
captured initial Colosseum state. Original menu sounds are restored; email alert-tone settings remain future work. Saving remains a future PC/campaign feature.

Party entries show the current HP and held item. Summary has the original
**Pokemon Info**, **Moves** and **Ribbons** pages, with animated SV models using
their Colosseum idle clips. Left/right changes page; up/down changes Pokemon
without changing page. Both stop at the ends. On Moves, Enter/A opens Info;
up/down selects a move, A marks it for switching, and another A swaps the two
moves. B cancels a pending swap, then leaves inspection, then exits summary.
Remaining PP follows the move, including into and back out of battle.
Switch changes the starting order of the two Pokemon, including
the model, animation and camera anatomy bindings in the next battle. The item
pockets contain the existing two Potions. Use restores up to 20 HP, with no
consumption on a fainted or full-health target. Give/Take transfers a Potion
between inventory and the selected Pokemon. Toss requires confirmation and
supports left/right quantity selection. Held Potions have no automatic battle
effect.

HP, move PP, party order, held items and inventory persist for the current
preview session. Battles take the field state and return their resulting HP,
PP and inventory on exit, including an early battle cancel. R during battle
restarts from that encounter's entry snapshot. R/Back outdoors only resets
Wes; editor Stop/Play resets the whole preview session. A wholly fainted party
cannot initiate another encounter; there is no healing PC or disk save yet.

## Battle Items and Pokemon menus

The battle command grid's **ITEM** and **POKEMON** entries open these same
restored screens, replacing the compact item list, party list and HP-only
inspection. They retain the current viewport, pocket slides, party entry motion,
summary pages/models and menu audio. The surrounding battle can continue its
idle animation; menu input does not operate the free camera or underlying HUD.

Battle Items offers **Use / Cancel**. A valid Potion target queues the acting
Pokemon's item action; it does not heal immediately. HP and inventory change
when that action executes. A queued Potion reserves one unit so the second
Pokemon cannot spend the same last Potion. Fainted/full-health targets show a
no-effect message. Empty pockets and fully reserved stock show Cancel.

Battle party entries offer **Summary / Switch / Cancel**. This prototype has
two active Pokemon and no reserves, so Switch explains why no replacement is
available. It does not reorder the active party or spend a turn. Summaries show
live HP/PP, stats and held items, including field party/move changes. Move details
are read-only during battle; Give, Take, Toss and move rearrangement remain field
operations. Back leaves inspection, summary and party in stages, then returns
to the acting Pokemon's command grid after the closing transition.

`BattleMenus` is a game-owned view/input adapter. It takes a disposable snapshot
from `BattleSession`, uses `FieldMenu` in battle context and returns an item
intent to the rules module. Both hosts route battle commands and modal input
through the same engine SDL action adapter, including controller selection,
focus/pause gates and fresh-press handling. Battle entry preserves the controller
selected in the field. Start/Tab can select a different connected controller.
Space also confirms in battle, preserving its previous control binding.

## Ownership and source fidelity

`src/game/field/FieldMenu` owns menu semantics, party and inventory. The game
preview draws recovered art through renderer-neutral Phlosion sprites/quads and
routes focus through the engine's existing UI/input APIs. BattleRules ABI 4
adds a validated battle Potion intent alongside the field-to-battle transfer. No Pokemon/menu policy was added to
the engine or to another game.

The source campaign, extraction instructions, exact hashes and observed versus
adapted behavior are in
[research FIELD_MENUS.md](../../../Research/Pokemon/PokemonGCAssetResearch/docs/colosseum/FIELD_MENUS.md).
The root, item pockets, initial party, P-star-DA card and email table use original
art and recovered layout records. Summary groups 0x53/0x54/0x57/0x58 restore
the frames, fonts, page colors, type/Contest badges and icons from retail.
The working extraction has modified summary textures, so this screen uses
separate verified retail atlases. Other action-dialog layouts are game-authored.
The root slides/fades over 15 source ticks (0.25 seconds),
using the source square-root position curve, and the selected button settles
30 source pixels left. The source programs and live positions/alpha were checked.
Party panels enter from x=-320 and x=700 to x=41 and x=297 using the same
15-tick square-root curve. Apart from these, the recovered PDA opening and pocket slides below, submenu
crossfades take 0.15 seconds (0.25 when entering/leaving the root), an
intentional adaptation that omits disc-loading waits. Closing remains modal
until its final frame. Animations stop when the Game viewport loses input focus.

P-star-DA, Snag List and email fill the existing Game viewport at both 16:9 and
21:9. Their background/header extend to both edges, the trainer card anchors
right, and tables expand their center sections. Decorative edges, portrait and
text retain uniform scale. No window, render target, Game aspect ratio or camera
projection is resized by the menu. The scanline shader remains an adaptation.
The selection marker uses the original 13/23/33-pixel concentric sprites,
common pivot and 14/-12/10-second rotation periods. Three private half-degree
rotation banks preserve its proportions through the existing sprite renderer.
Other submenus retain their centered source proportions.

Summary models render during the world's 3D pass; the recovered frames and
text draw afterward. Engine model-render ABI 6 adds only generic NDC lens shift,
with zero preserving existing callers. The game chooses the model, animation,
camera and pane. The grid strip is decoded to linear color for that pass, and
the source multiply-blended header ramp is published as a black alpha mask.
Model framing and SV shading are adaptations, not a claim of original-model
pixel parity. The summary's nature/origin/ability descriptions are prototype
profile metadata; existing battle stats remain authoritative. EXP totals are
derived from current level/progress and the two species' cubic growth curve.
Ribbons are empty and Contest effects are read-only reference information;
this does not add contests, ribbon awards, nature stat calculation or progression.

Six original MusyX cues supply opening, cursor movement, confirmation, back,
closing and the PDA device startup. The latter is source cue 0x448: two tones
120 ms apart, played once when the device begins after the root slide.
Game-owned events feed the existing engine mixer and SDL output; muted
verification still decodes and mixes the PCM. Focus loss/reset discards pending
sounds, and field output shuts down before the battle handoff. Generic back cues
are used consistently across supported submenus rather than reproducing every
retail sound-group override or overlapping open/close callback. Set
`PHLOSION_FIELD_AUDIO_OUTPUT=0` for a null sink; it otherwise follows
`PHLOSION_BATTLE_AUDIO_OUTPUT` (default on).

The private publication lives at
`D:/ProjectData/Games/PokemonCyberpunk/FieldMenus`. `Launch-Editor.ps1` checks
its source ID and texture/font/audio/device/cursor hashes. Override with `-FieldUiRoot <path>`.
For a direct runtime launch, set `PHLOSION_FIELD_UI_ROOT` to that directory and
`PHLOSION_FIELD_PROFILE_JSON` to the game profile, alongside the existing battle
and scene inputs. A missing publication produces a setup error; it is not
silently replaced with unrelated art.

## Verification

`tools/Verify-Battle-Menus.ps1` covers party, both model summaries, paused move
details, ribbons, unavailable switching, nested return, pockets, invalid and
queued Potion targets, reserved stock, resolution and field return. It captures
14 stages on both hosts, all three APIs and both aspects (168 cases). The oracle
checks authoritative data and timing, menu state, model/art pixels, fixed viewport
and image parity. Its replay holds confirm across opening, cancel across closing,
and confirm across focus loss. Evidence is under `artifacts/battle-menus`.
`-AudioOutput -OnlyScreen party -OnlyRenderer d3d12 -OnlyAspect 16x9`
checks actual SDL output in both hosts with battle audio also enabled; it stores
separate evidence under `artifacts/battle-menu-audio`. This verifies device
opening and mixed PCM, not a listening test.
The existing battle capture shortcut skips early 3D submissions while preserving
all fixed input/rules/menu ticks; 40 warmup ticks also cover the replay's pause.

CPU contracts additionally check battle-only options, immutable browsing,
invalid/no-effect intents, stock reservation, actual healing on resolution,
held-item/stat transfer, pointer hit regions at both aspects, focus/pause/cancel
priority, inherited controller selection and held controls during pad reselection.


`tools/Verify-Field-Summary.ps1` checks 14 party/summary phases across both hosts,
three renderers and two aspects (168 cases). State checks cover navigation,
move order and PP, model identity after switching party members, pause and
unchanged viewport dimensions. Reviewed image-region fingerprints, model pixels
and renderer/host parity cover the rendered content. Evidence stays under
`artifacts/field-summary`; source research is in PokemonGCAssetResearch's
`docs/colosseum/PARTY_SUMMARY.md`.

`CyberpunkFieldMenus` checks modal focus/rearming, pocket navigation, healing,
held items, party/move order, summary pages, nested cancel behavior, spent-PP
preservation, toss cancellation and atomic battle handoffs. The
existing battle rules and starter-move contracts also cover the changed rules
module. `tools/Verify-Field-Menus.ps1` captures root, P-star-DA, Snag List, email,
Items, Balls, party, summary and closed state in runtime/editor, OpenGL/Vulkan/
D3D12, at 16:9/21:9. The content oracle checks menu data, frozen field position
and camera, expected art and image parity; raw captures and logs remain in
`artifacts/field-menus`. `tools/Verify-Field-Session.ps1` checks a virtual controller, focus loss while
confirm is held, unplug/reconnect, Potion use, a party swap, matching battle
models/animations and return to the field with the same state. Its evidence is
under `artifacts/field-session`. `tools/Verify-Field-Presentation.ps1` captures
opening, settled, selection, PDA device/unfold/panel entry, both pocket-slide
directions and closing frames. Its oracle verifies
animation progress, exact-once sound events, nonzero PCM, unchanged viewport
dimensions, held-input release and renderer/host parity in
`artifacts/field-presentation`. These checks do not claim physical controller
operation or a listening test. `tools/Verify-Field-Audio.ps1` additionally checks
actual SDL device opening/queued PCM and focus/pause cutoff in both D3D12 hosts;
use `-NullOutput` when no audio device is available. `-Pda` verifies pause before
the device cue, audible PCM after resume, focus-loss cutoff and no replay on
refocus. Presentation captures verify all three selected rows against the ring
atlas phase and check circular bounds at both aspect ratios.


## Original device and pocket motion

The Items pocket frame and selected-row ornament stay fixed. The title and list
slide together, clipped to the original 338-pixel page width. Both directions
and wraparound use 22 source pixels per 60 Hz tick (about 0.256 seconds).
The description and selected pocket marker update with the destination pocket.

Opening P-star-DA now slides the root away, plays the recovered physical device
unfolding and camera zoom, then brings in the header and right profile panel
independently. Device art is rendered from the original pda_00 model and action,
with the camera's previously unsupported straight spline restored. The light's
separate PATH track is also restored: it holds through frame 18, then sweeps
across the device through frame 29. Ambient illumination, an additive screen
highlight and removal of unsupported cast shadows restore the missing glint
and remove the false dark triangle. The short
clip uses three private RGBA atlases in FieldMenus/device. This is a baked UI
asset: it uses the existing generic sprite renderer and does not change the
world camera or viewport. The device keeps its proportions; the subsequent
PDA interface continues to fill both 16:9 and 21:9 viewports.

The pocket slide and device opening hold UI navigation until ready and require
fresh input afterwards. Focus loss and pause freeze the animation. Existing
menu sounds and field/battle state ownership are unchanged.

Provenance and qualifications are in PokemonGCAssetResearch's
docs/colosseum/FIELD_MENUS.md. Device geometry, action, camera and light paths are
source assets; Eevee diffuse/per-pixel specular shading, a gamma-2.2 transfer and
640x480 baked presentation are adaptations,
not a claim of pixel-identical GX rendering. The load stall before the source
PDA animation is omitted. Other submenu crossfades and the signal shader remain
adaptations. Ring rotations are quantized to half a degree; source crop sizes,
pivot, row changes and signed periods are preserved.
