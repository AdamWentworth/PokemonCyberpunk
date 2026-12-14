# Reviewing hair detail on a Wes export

Run this review in the game checkout. It compares two ways of selecting the
**existing** close and gameplay hair meshes. Neither step publishes a model.
Keep private models, profiles for works in progress, bindings and captures
under an ignored task directory. Use a fresh destination for every comparison.

## Compare a prepared model

Use Python 3.11 or newer. A station package contains `wes.glb`, `lod.json`,
`cloth.json` and `hair-wind.json`. For an unpublished model, pass the guide
cooker's output GLB instead. Its siblings must have the same stem and
`.lod.json`, `.cloth.json` and `.hair.json` suffixes.

```powershell
$work = ".phlosion/agent-work/wes-review-$([guid]::NewGuid())"
New-Item -ItemType Directory -Path $work | Out-Null
$model = ".phlosion/characters/wes-v004"
py -3.13 tools/review_wes_detail.py $model "$work/check"
```

Check `inventory.json` for input hashes, head anchor, draw pairs, ribbon
count and triangles for each level. Counts come from indexed draws in the
default GLB scene. Unused source meshes are excluded. The tool checks both
motion profile hashes and matches hair banks to the ordered detail pairs.
The `distance` copy preserves all four files. Only the `projected` copy's
LOD map gains a reference view. The default calibration is 1080 pixels high
at 45° vertical FOV. Change it with `--reference-height` and
`--reference-fov`. The original distances and motion history stay intact.

## Replay inside the stand

Use a prepared Windows station and a current RelWithDebInfo runtime. The
frame summarizer comes from the sibling PhlosionEngine checkout. Pass
`--runtime` for a different build. If the editor needs an explicit pinned
VFXLibrary root, supply the same `-VfxLibraryRoot` as for normal launch.

```powershell
$bindings = "$work/bindings.json"
tools/Launch-Editor.ps1 -SkipBuild -OutskirtStation -SkipOpening -ExportPreparedEnvironment $bindings
py -3.13 tools/review_wes_detail.py $model "$work/timing" --bindings $bindings --repeat 2
py -3.13 tools/review_wes_detail.py $model "$work/low" --bindings $bindings --height 1080 --pitch 0.18 --repeat 2
py -3.13 tools/review_wes_detail.py $model "$work/cooler" --bindings $bindings --height 1080 --pitch 0.18 --view cooler --repeat 2
py -3.13 tools/review_wes_detail.py $model "$work/shelf" --bindings $bindings --capture
py -3.13 tools/review_wes_detail.py $model "$work/zoom" --bindings $bindings --portrait --capture
```

The hidden runtime defaults to a temporary player start at the medicine
shelf, fixed input replay, clear weather at 21:00 and Medium at 1280 × 720.
Use `--view cooler` for a second sightline. Set `--pitch` in radians to
change the initial angle, or omit it for the default camera. Each row in
`comparison.json` records the final camera, including obstruction and actual
distance. Compare runs within a view. A small change in framing can change
which detail level is used, even at the same resolution.
The field preloads the battle trainer. A different GLB gets a temporary
cast scene with its own hash and the LOD anchor as the camera target.
For that comparison the tool skips battle arrival because the guide cook
can precede the held-ball attachment. Verify the final trainer separately,
including `Bone_44` for the throw. The export still needs compatible clips
and a valid station rig. `--portrait` magnifies the field camera to 23°.

Each pair checks the final camera and animation state. Inspect the per-run
`report.json`, `summary.json` and, when requested, `image.png`.
`comparison.json` gives actual player triangles and whole-frame CPU and GPU
times. Time without capture on an idle machine. Each run skips 30 frames
and measures 90 by default. The second pair reverses the order. D3D12 and
Vulkan both run unless restricted with `--api`. Repeat at `--height 1080`
and `--height 2160` before choosing a policy. A lower draw count does not
remove either mesh from memory.

## Fit another model from the same pipeline

Start with a compact, pre-guide GLB in metres, its matching cloth profile
and the paired hair map. Do not feed the already split station package back
into the cooker. Preparing the two mesh levels is a separate export step.

1. Give each map group a unique pair of draw node names in close, gameplay
   order, one distance in metres, a common head `anchor` and
   `preserve_motion_history` set to true. Each draw needs a parent, one
   indexed primitive, a head-only skin and the same inverse bind transform.
   Gameplay vertices must match close vertices by position and UV.
2. Copy [the V004 fit](../config/characters/wes_hair_fit.json) to the
   private job. Set `output_stem` and the single-primitive face mesh node
   `temple_surface`. Measure the scalp center and radii in bind space.
   The temple grid uses a YZ minimum in metres and a count of millimetre
   cells per axis. The head is centered on the X = 0 plane.
3. Refit [the guide settings](../config/characters/wes_hair_guides.json)
   where the silhouette changes. Check guide roots, temple probes, fitted
   contact points, colliders and the shoulder garment draw names and anchors.
   Regenerate the coat bindings for changed geometry. Verify the cloth
   profile belongs to the input GLB before binding the hair.
4. With NumPy available, place those private inputs in `$work/input` and
   run the following commands. Use the new `$model` in the replay above.

```powershell
$src = "$work/input"
$fit = Get-Content -Raw "$src/fit.json" | ConvertFrom-Json
python tools/cook_wes_hair_guides.py "$src/compact.glb" "$src/lod.json" "$src/cloth.json" "$src/guides.json" "$work/cooked" --fit "$src/fit.json"
$model = "$work/cooked/$($fit.output_stem).glb"
py -3.13 tools/review_wes_detail.py $model "$work/new-check"
```

Inspect `cook-receipt.json` for per-group geometry and guide coverage. Recheck
the [hair contact replay](TEST_PLAN.md#hair-contact-replay), transitions,
temples, nape, cloth and battle gestures on the final animated export.
If the GLB changes during motion preparation, verify and rebind its sidecars
before repeating the comparison. A renamed copy only tests the pipeline.
A revised head or hairstyle needs its own visual and motion checks.

Publication is separate. Follow the [package handoff](ENVIRONMENT_ASSETS.md)
and review the launcher, content paths, export selection and trainer binding
for the new release. The camera target should follow the new head. Preserve
the original reference scene.

## V004 shelf measurement, 2026-12-13

The installed `wes-v004/2026-12-12-motion` has 85 paired groups and 6,308
ribbons. At 720p the obstructed shelf camera selected 921,337 hair
triangles by distance and 464,017 by projected size. With the same 385,715 other triangles
the player total fell from 1,307,052 to 849,732. Both zoomed views retained
the close mesh. The regular views had small edge differences. Qt Play
also selected the same two triangle counts at the shelf on both APIs.
A separate D3D12 capture pair at 1080p reproduced those counts in the
standalone runtime. Only the 720p runs below were timed without readback.

The default guide cook reproduced the previous pre-motion GLB, LOD,
cloth and hair files byte for byte. A test copy with renamed face and hair nodes,
a different head anchor and a 2.65 m switch passed the offline cook
and both Vulkan field replays. Its geometry was unchanged. Those counts
describe V004 only.

| GTX 1070, 720p Medium | Distance GPU ms | Projected GPU ms | Distance CPU ms | Projected CPU ms |
| --- | ---: | ---: | ---: | ---: |
| D3D12 | 21.32 | 20.20 | 24.68 | 24.84 |
| Vulkan | 24.86 | 23.48 | 25.88 | 24.42 |

These are means of two run medians per condition, with no image readback.
Peak asset bytes stayed the same. The shelf results do not establish a
general frame rate gain. Keep the published distance rule. The
[earlier camera trials](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/agent-work/character-rendering/2026-12-12-frame-time.md#camera-and-detail)
showed extra full-detail frames at 2160p during the opening. The
[geometry trials](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/agent-work/character-rendering/2026-12-12-frame-time.md#geometry-trials)
also found visible changes from further mesh simplification.

The 1080p framing comparison
on the test workstation varied camera pitch on the same hardware. Keep those measurements
separate from the GTX 1070 runs below.
