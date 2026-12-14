# Browsing project assets

Open PokemonCyberpunk through the normal editor project picker or
`tools/Launch-Editor.ps1`. Use **Content Drawer** or **Ctrl+Space** to show
or hide the Content Browser.

- Use **Sources** or the thumbnail grid to open a content folder. **Search
  folders** narrows the Sources tree. Asset search includes the selected
  folder's descendants. The **Settings** menu offers **Include subfolders**
  for ordinary browsing, tile sizes, and list view.
- **Project Content** contains the assets owned by PokemonCyberpunk.
  **Libraries** contains the shared Pokemon mount, recovered Colosseum
  assets, and reusable battle effects. Select **Content** to search across
  those sources and the **Workspace** together.
- **Workspace** shows drafts from `.phlosion/workspace`. Put a supported
  image or cooked asset there and click **Refresh** to browse it. Workspace
  files stay outside the game's content mounts and review exports.
- **Used in This Scene** gathers direct Outliner references and game-reported
  dependencies, including active location assets, battle cast, and surfaces.
  **Favorites** keeps bookmarked assets from any source.
- Use **Filters → Asset type** to narrow a folder to textures, materials,
  meshes, or other types. Click an active filter above the results to remove
  it. Right-click an asset to open it, add it to **Favorites**, or show it
  in its folder. The Sources panel lists Favorites across the project.
- Under **Libraries**, **Battle VFX** contains the game’s move collections. **Models / Colosseum** separates
  Pokemon and Trainers. **Characters → Pokemon** groups each cooked prefab
  with its material slots and textures.
- Battle-effect thumbnails show a frame from the running effect. The project
  Pokemon and featured shared-library Pokemon use full-model renders with their
  textures and variant colors. Double-click a tile to inspect the model or play
  the effect.
- **Environment → Fuel Station** contains the canopy, pump island, reusable
  fuel pump, and the pump's material and texture maps. **Outskirt Stand**
  contains the building, **Road** contains the asphalt and markings, and
  **Ground** contains the forecourt, **Desert Stone**, and **Desert Scrub**. **Surfaces** holds
  maps and materials shared across those folders.
- In **Libraries**, **Environment → Outskirt Stand** contains the recovered interior,
  exterior, and departure truck in their own folders. **Characters → Outskirt
  Stand** contains the residents, Folly, and Trudly. These previews load on
  demand from the prepared Colosseum packages from either Outskirt location.
  Select the **Colosseum reference** location to play the room and opening.

Select a model and choose **Preview** to inspect it in the viewport. Drag
**Outskirt Fuel Pump**, **Desert Stone**, or **Desert Scrub** into Scene or
choose **Add to Scene**. Right-click a placeable asset and choose **Select Scene
Instances** to find its Outliner actors. Scrub copies share the authored leaf
atlas, wind, and distance levels of the forecourt vegetation.
[Station editing workflow](EDITOR_SCENE_MODEL.md)

Choose **Asset Parts** next to search on a cooked character such as **0197 Umbreon SV** to
inspect its skeletal mesh, joints, material slots, bound textures, and clips.
The asset's right-click menu also offers **Inspect Asset Parts**. **Inspect
Parts** above an open model preview opens the same panel. Fuel Station and
exterior assets show the geometry and materials used by the selected assembly
part. Select a texture to see its image and bindings. **Browse Asset** opens a
linked material or texture in its content folder. Double-click it to see the
source details and preview image.

## Field character inspection

Choose **Characters → Wes → Wes Gameplay Mesh** to inspect the model used
in the field. **Asset Parts** shows material face and opacity modes,
cutoff, roughness, reflectance and textures. With a detail profile loaded,
the LOD Group rows show the distance anchor and switches. The
[character review](EDITOR_SCENE_MODEL.md#character-review) explains which
inputs affect the field, library preview and battle.

## Available move effects

| Move | Preview entries |
| --- | --- |
| Bite | Attack, Damage |
| Confusion | Attack, Damage |
| Moonlight | Healing effect |
| Helping Hand | Attack, Support |
| Growl | Attack |
| Quick Attack | Impact |
| Reflect | Barrier |
| Morning Sun | Healing effect |
| Swift | Attack, Damage, Combined |
| Tackle | Impact |
| Tail Whip | Attack |

Headbutt is bound in battle and has
no separate preview tile. These 16 entries use the existing VFXLibrary
portable effects, with playback, speed and timeline scrubbing. Turn on **Preview sound** in the preview Inspector
to hear an effect's authored cues alongside the animation. Pause, seek, speed,
and mute also control the audio. Preview sound starts muted when you open the editor.
Quick Attack's Pokemon afterimage is part of battle
presentation; its standalone entry previews the impact particles.

Open **Project Content → Sound Effects** to audition the prepared battle
cries and recorded weather layers. Open a sound and press **Play** to hear it once.

## Local thumbnails

Qt looks for rendered previews under `content/thumbnails/` in the game
checkout. This ignored directory can be empty on a new machine. The editor
can still list assets and generate supported previews from local data.
A missing rendered tile does not mean its model is missing.

Restore a private copy to the same path or generate the tiles from prepared
content. Keep the PNGs out of Git and public distributions. Restoring the
tiles alone does not install the assets needed for Play.

To regenerate the thumbnails, export the prepared inputs with
`tools/Launch-Editor.ps1 -SkipBuild -ExportPreparedEnvironment <file>` and
pass the file to `py -3.13 tools/capture_asset_thumbnails.py --environment <file>`.
Use `--asset <catalog-id>` to update individual tiles or `--shared all` to
include the rest of the mounted Pokemon library. Use `--skip-existing` to
resume a batch. The tool skips optional Colosseum models missing from the
prepared package and keeps raw captures and logs under
`.phlosion/agent-work/rendered-thumbnails`.

## Original Colosseum cast

Umbreon, Espeon, Poochyena, Zigzagoon, Wes and Rider Willie are available with
their recovered animation clips. The Inspector supports clip selection, bind
pose, pause/play, speed, timeline scrubbing, orbit, framing and mesh visibility.
Original source clip names are retained, including partial-pose clips.
Use the native preview’s lighting and material views for glTF inspection.
The cooked Scarlet/Violet viewer has its own controls.

The four Pokemon exports retain authored colors, texture-edge wrapping, native
image resolution and transparent overlays. Umbreon's rings are visible using
their source lit material sample. Geometry, rigs and skeletal clips are unchanged;
Wes and Willie retain their previous exports. Material UV animation (including
the ring pulse and blink atlases), environment reflections and full TEV lighting
remain approximations, so these are not yet retail material parity.

The launcher sets `PHLOSION_COLOSSEUM_MODEL_ROOT` to `<DepotRoot>/BattleCast` and
`PHLOSION_VFX_LIBRARY_ROOT` to `D:/Projects/VFX/VFXLibrary`. Models use the existing
`<species>/output/<species>_engine.glb` exports. No extracted assets are tracked
in Git. Only the selected preview is loaded; selecting another battle asset
releases its predecessor's graphics scope. If an optional file is unavailable,
the Inspector reports the missing input when selected instead of blocking startup.

Use `tools/Verify-Battle-Assets.ps1` for all 24 representative previews in Qt
on D3D12 and Vulkan. Build the Qt editor in the same configuration as the staged
game plugins. The report checks the requested pose, rendered content, catalog
categories and cross-renderer image parity.

Run `py -3.13 tools/verify_colosseum_material_details.py` for close-up Qt
captures of Espeon, Poochyena, Umbreon, and their shiny variants. It checks four
animated poses and camera angles per model on D3D12 and Vulkan, including
Espeon's gem. Use `--output-root` to choose the evidence directory.
