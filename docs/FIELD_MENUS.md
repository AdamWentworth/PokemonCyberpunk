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

Party entries show the current HP and held item. Summary shows current stats,
moves and PP. Switch changes the starting order of the two Pokemon, including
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

## Ownership and source fidelity

`src/game/field/FieldMenu` owns menu semantics, party and inventory. The game
preview draws recovered art through renderer-neutral Phlosion sprites/quads and
routes focus through the engine's existing UI/input APIs. BattleRules ABI 3
adds a validated field-to-battle transfer. No Pokemon/menu policy was added to
the engine or to another game.

The source campaign, extraction instructions, exact hashes and observed versus
adapted behavior are in
[research FIELD_MENUS.md](../../../Research/PokemonGCAssetResearch/docs/colosseum/FIELD_MENUS.md).
The root, item pockets, initial party, P-star-DA card and email table use original
art and recovered layout records. Detailed summary and action-dialog layouts
are game-authored. The root slides/fades over 15 source ticks (0.25 seconds),
using the source square-root position curve, and the selected button settles
30 source pixels left. The source programs and live positions/alpha were checked.
Apart from the recovered PDA opening and pocket slides below, submenu
crossfades take 0.15 seconds (0.25 when entering/leaving the root), an
intentional adaptation that omits disc-loading waits. Closing remains modal
until its final frame. Animations stop when the Game viewport loses input focus.

P-star-DA, Snag List and email fill the existing Game viewport at both 16:9 and
21:9. Their background/header extend to both edges, the trainer card anchors
right, and tables expand their center sections. Decorative edges, portrait and
text retain uniform scale. No window, render target, Game aspect ratio or camera
projection is resized by the menu. The animated scanlines and cursor ring are
source-inspired presentations; their shader/ring timing is not an exact retail
reconstruction. Other submenus retain their centered source proportions.

Five original MusyX cues supply opening, cursor movement, confirmation, back and
closing. Game-owned events feed the existing engine mixer and SDL output; muted
verification still decodes and mixes the PCM. Focus loss/reset discards pending
sounds, and field output shuts down before the battle handoff. Generic back cues
are used consistently across supported submenus rather than reproducing every
retail sound-group override or overlapping open/close callback. Set
`PHLOSION_FIELD_AUDIO_OUTPUT=0` for a null sink; it otherwise follows
`PHLOSION_BATTLE_AUDIO_OUTPUT` (default on).

The private publication lives at
`D:/ProjectData/Games/PokemonCyberpunk/FieldMenus`. `Launch-Editor.ps1` checks
its source ID and texture/font/audio/device hashes. Override with `-FieldUiRoot <path>`.
For a direct runtime launch, set `PHLOSION_FIELD_UI_ROOT` to that directory and
`PHLOSION_FIELD_PROFILE_JSON` to the game profile, alongside the existing battle
and scene inputs. A missing publication produces a setup error; it is not
silently replaced with unrelated art.

## Verification

`CyberpunkFieldMenus` checks modal focus/rearming, pocket navigation, healing,
held items, party order, toss cancellation and atomic battle handoffs. The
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
use `-NullOutput` when no audio device is available.


## Original device and pocket motion

The Items pocket frame and selected-row ornament stay fixed. The title and list
slide together, clipped to the original 338-pixel page width. Both directions
and wraparound use 22 source pixels per 60 Hz tick (about 0.256 seconds).
The description and selected pocket marker update with the destination pocket.

Opening P-star-DA now slides the root away, plays the recovered physical device
unfolding and camera zoom, then brings in the header and right profile panel
independently. Device art is rendered from the original pda_00 model and action,
with the camera's previously unsupported straight spline restored. The short
clip uses three private RGBA atlases in FieldMenus/device. This is a baked UI
asset: it uses the existing generic sprite renderer and does not change the
world camera or viewport. The device keeps its proportions; the subsequent
PDA interface continues to fill both 16:9 and 21:9 viewports.

The pocket slide and device opening hold UI navigation until ready and require
fresh input afterwards. Focus loss and pause freeze the animation. Existing
menu sounds and field/battle state ownership are unchanged.

Provenance and qualifications are in PokemonGCAssetResearch's
docs/colosseum/FIELD_MENUS.md. Device geometry, action and camera path are source
assets; Eevee material lighting and 640x480 baked presentation are adaptations,
not a claim of pixel-identical GX rendering. The load stall before the source
PDA animation is omitted. Other submenu crossfades and the signal/cursor shader
remain adaptations.
