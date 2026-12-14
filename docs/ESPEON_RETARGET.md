# Seated Colosseum motion on SV Espeon

Select **0196_Espeon_SV_Colosseum** in Assets. The separate prefab preserves the
canonical SV mesh, rig, weights, materials, textures and all 77 original clips.
Indices 77–80 append `GC_Espeon_Idle`, `GC_Espeon_Attack`, `GC_Espeon_Damage`
and `GC_Espeon_Faint`. The normal battle scene uses these roles; the source has
one full-body attack action, shared by physical and special presentations.

**0196_Espeon_SV_Shiny_Colosseum** adds a separate shiny counterpart with the
same accepted animation payload, hind-leg corrections and animated gem glint.
Its initial fur palette came from shiny Colosseum Espeon's `eifie_mat_11` swatch,
sRGB `(221, 255, 136)`. The accepted hind legs now set one shared body color,
sRGB `(187, 203, 108)`, sampled as an area-weighted median of 469 hind-leg
triangles. The first recolor amplified painted regional differences and used
different gains per atlas, exposing seams. The current recipe removes that
regional albedo color/shading and retains only fine luminance detail, bounded
to +/-4% in linear RGB. Both fur atlases use the same color; lighting still
shades the body naturally. Non-green pixels and alpha remain unchanged.
Only `body_a`/`body_b` base textures change; SV shiny eyes, inner ears, red gem,
normals and surface parameters remain intact. The original shiny SV prefab and
the default regular battle lineup are unchanged.

`config/assets/espeon_shiny_colosseum_package.json` pins the native/cooked files
and texture dependencies. The same restore and verification commands below
cover both Espeon variants. `tools/Verify-Shiny-Espeon.ps1` captures the shiny
derivative's idle, attack glint and planted attack in runtime/editor on all
three APIs and both aspect ratios. The catalog's `espeon-shiny-gc-*` cases
cover all four body clips, glint peaks and the original SV pose; run
`verify_shiny_espeon_captures.py --catalog <output>` with these cases plus the
canonical `espeon-shiny` control. The palette matches source color inputs under
SV shading; it does not reproduce Colosseum's complete lighting pipeline.
The research `audit_espeon_fur_seams.py` compares 369 shared physical vertex
pairs across UV/material boundaries. Mean albedo discontinuity across the two
fur materials fell from 25.63 to 2.10 encoded levels. Current evidence is under
`artifacts/espeon-shiny-seams`; `seam-comparison.png` shows the earlier and
corrected idle, attack and faint poses.

The target calibration starts with SV's seated rest pose, then aligns its body
heading and torso/neck directions to the source. Canonical local joint offsets
remain fixed. Limb solving follows source contacts without stretching bones.
During the collapse, support constraints release into the source limb directions;
a mesh-based vertical correction keeps the differently proportioned SV body
above the floor, including the interpolated poses between source keys. The head
reference tucks the chin down 15 degrees. Supporting clips solve against the
skinned source and target soles, including the long SV hind foot/toe segments.
Rear ankle/toe directions follow the actual source segments instead of retaining
the roughly 40-degree slope of SV's seated reference. This keeps the rear ankles
flatter through idle, attack and damage while preserving planted sole heights.
The flattened stance uses Colosseum's hip-to-hock placement with SV's own
foot/toe lengths. Both rear joints retain the authored SV hinge orientation,
preventing the skin twist and nearly straight attack knee missed by the earlier
contact-only checks. Faint releases support while keeping slight knee flexion.
Stable anatomical elbow/knee planes prevent limb flips. Shoulder rotation and
chest balance accommodate the SV foreleg reach without stretching bones.

Confusion starts the action at its existing attacker-camera cut, tick 54, and
plays through tick 303. Other moves use the shared start tick 32. Full damage
and faint clips hold action completion until they finish. Keys use seconds;
rendering remains uncapped and interpolates between keys. Source keys remain at
30 Hz; the solved derivative is baked at 120 Hz and checked at 240 Hz. Source
subframes interpolate recovered local transforms rather than the imported
Blender curves, which introduced between-key spikes.

The package manifest is `config/assets/espeon_colosseum_package.json`. Restore
through `tools/Restore-Pokemon-Models.ps1 -Apply`; verify with
`py -3.13 tools/verify_umbreon_retarget.py --species espeon`. Source recipes and
limits are in `PokemonGCAssetResearch/docs/retarget/ESPEON_SV.md`.
The editable blend and source/SV pose reviews are under
`D:/Projects/Research/Pokemon/Colosseum/Retargeting/EspeonSV`.
The earlier comparison reel is archived with its original bake in `before-refinement`.

The source gem glint is an unlit alpha billboard scaled by `Bone_81`. The
derivative attaches a separate quad over the SV gem using the recovered 32×32
RGBA texture, quad dimensions, authored quad pivot and linear scale/position keys.
Attachment positions retain the source's horizontal/vertical offset as fractions
of gem width/height: the main peaks sit about 15% left and 7–8% above center.
The accepted 2 mm clearance above SV's differently shaped gem prevents clipping.
Its plane follows the
camera while preserving the attachment's projected roll. The red `body_c`
material stays unchanged. Idle peaks at source frames 27 and 48, Attack at 77
and 89; Damage and Faint keep the quad collapsed. Source eye-expression atlases
remain unmapped. Confusion's entry is
aligned to the existing camera program; other move associations are authored
game choreography.

The billboard/contact correction and its verification are recorded in
the current checkpoint.
The subsequent hind-leg repair and its independent anatomical audit are recorded
in the research report (external `PokemonGCAssetResearch/docs/agent-work/espeon-hind-leg-repair/REPORT.md`).
The preceding emission-based attempt is recorded in
the refinement checkpoint.
The earlier full move-binding and 15/60/240-Hz Confusion checks are recorded in
the original checkpoint.
