# Outskirt travel

The detailed station uses its editable perimeter,
with every edge leading to the world map. The southern edge crosses the road;
the separate battle arena beyond it does not enlarge exploration space. The rules below describe
the retained Colosseum reference geometry; both locations share the same map UI.

The reference scene's `exit_boundary.edges` reproduces the four world-map exit walls in
Colosseum's S1_out collision region 2, scaled from source units by 0.1. This is
not a circle: south Z=9.615865m, west X=-13.015390m, east X=18.619986m, with a
southwest diagonal. Each wall retains its source endpoints; there is no invented
north exit. The train and existing scene collision bound the northern approach.
Movement is swept against the horizontal segments so running cannot skip them.
Cutscenes, battle and field menus retain input ownership.

Outskirt Stand is the sole destination. Enter, E or controller A returns to its
safe starting position. Escape/B returns there too. Release inputs before
confirming after opening/resuming. Short fades cover the position change;
movement and camera input are blocked during travel. Party, inventory and story
progress stay in the same session, so a completed opening does not replay.
F6/Stop-Play retain their explicit opening reset when back in the field.

The map uses retail menu 0xbd: map art, rounded photograph frame, translucent
panels, original destination description and font, A/B icons, crosshair and red
destination diamond. The selected node is at (509,251) in the original 640x480
layout. Its white corners expand/contract using the recovered 12..20 spread and
0.5 step; the inner diamond pulses between alpha 64 and 255 at 8 per tick.
Animation pauses with input suspension and remains continuous through the fade.
The 4:3 layout fits the existing viewport without changing its dimensions or
stretching the UI. Wider screens retain dark margins.

Exit geometry, static layout and cursor rules are source-backed and compared
with an isolated retail Dolphin run. Fade timing, sound reuse and the safe
return spawn remain Cyberpunk adaptations. Retail vehicle travel between
locations is not implemented; background locations have no selectable nodes.

Private assets live under `FieldMenus/world-map`. Restore with:

```powershell
py -3.13 D:/Projects/Research/Pokemon/PokemonGCAssetResearch/tools/colosseum/recover_world_map.py `
  D:/Projects/Research/Pokemon/ColosseumXD/Colosseum/GameFilesExtracted/root/world_map.fsys `
  D:/ProjectData/Games/PokemonCyberpunk/FieldMenus/world-map `
  --dol D:/Projects/Research/Pokemon/Colosseum/BattleHud/vanilla/Start.dol `
  --collision D:/Projects/Research/Pokemon/Colosseum/OutskirtOpening/source/16-S1_out.bin
```

The recipe verifies archive, DOL and collision hashes and publishes a v2 manifest
with textures, retail records, description and boundary provenance. The launcher
checks the publication. Extracted art/text remain outside the repository.

`CyberpunkWorldMapContracts` checks each source edge, finite endpoints, shared
corners, segment limits, fast crossing, pause, held confirmation and repeated
return. `tools/Verify-Outskirt-Map.ps1` checks runtime/editor on all three APIs,
plus widescreen, repeat travel and completed-opening preservation. The oracle
checks modal state, crossings, spawn, story state, destinations, party, terrain
and retail UI pixels. Replays hold A across departure and attempt blocked
menu/reset actions before a fresh confirmation.
