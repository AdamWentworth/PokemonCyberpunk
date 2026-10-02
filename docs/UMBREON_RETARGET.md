# Umbreon Colosseum animations

Select **0197_Umbreon_SV_Colosseum** in the editor Assets panel. This separate
Character Prefab retains the original SV model/material definitions and all 77 original
clips, plus Idle, Physical, Damage, Faint, Special_A and Special_B at indices
77–82. Their names start with `GC_Umbreon_`.

`config/assets/umbreon_colosseum_package.json` pins the package. Restore it with
`tools/Restore-Pokemon-Models.ps1 -Apply`; check it with
`py -3.13 tools/verify_umbreon_retarget.py`. Verification covers original IR and
payload bytes, identical cooked mesh/skin payloads, all original clips,
new track invariants and publication hashes. Cooked materials add masked ring
emission and an alternate base texture for pulse clips. The catalog has 582 Pokemon prefabs:
570 mounted Autochess assets, eight originals, and regular/shiny derivatives of
both Umbreon and Espeon. The originals remain unchanged.

## Ring pulse (2026-10-01)

Both **0197_Umbreon_SV_Colosseum** and **0197_Umbreon_SV_Shiny_Colosseum**
carry ring pulses on all six added clips. Regular rings pulse from neutral dark
to yellow; shiny rings pulse from neutral dark to the teal sampled from SV's
shiny texture. Both use the regular Colosseum brightness envelope, normalized
to zero at its minimum. There is no white flash or shiny channel flicker.
The 120-Hz material curves interpolate independently of the skeletal key rate
and follow each clip's playback/reset.
The shiny package is pinned by `config/assets/umbreon_shiny_colosseum_package.json`.

SV's layer-2 mask confines emission to the rings on `body_b`. An alternate base
texture removes their pigment while a pulse clip is active, including at zero
emission, so the trough is truly dark. Fur, eyes, normals and skeletal motion
are preserved. Original textures remain intact; all 77 original SV clips retain
their previous appearance. The regular battle actor uses the updated
package; the shiny derivative is separately selectable in Assets.

`tools/Verify-Umbreon-Rings.ps1` covers dim/peak Bite phases for both variants
across runtime/editor, both aspect ratios and all three APIs. The catalog's
`umbreon[-shiny]-gc-rings-{dim,color,peak}` cases cover the idle color progression;
`verify_umbreon_ring_captures.py --catalog <capture-directory>` rejects missing
dark troughs, wrong hues, white flashes and emission leaking over the fur. The
canonical and `umbreon[-shiny]-gc-original` cases check unchanged SV appearance.
Source-to-PHAN comparison
is `PokemonGCAssetResearch/tools/retarget/audit_umbreon_rings.py`.

The comparison blend and reel are under
`D:/ProjectData/Research/PokemonColosseum/Retargeting/UmbreonSV`. Research recipes,
mapping, evidence and limits are documented in the sibling repository's
`PokemonGCAssetResearch/docs/retarget/UMBREON_SV.md`.

GL/Vulkan/D3D12 viewer checks cover all six clips. Two Physical samples separated
by 1/240 second verify interpolation. Keys use seconds; render FPS is unrestricted.
The game selects this package for every regular Umbreon battle role. Idle,
Physical, Damage and Faint use their matching recovered clips. Special_A is the
default special action (including Helping Hand); Moonlight uses Special_B.

Idle preserves the full Colosseum torso rotation with planted front paws and
the SV rig's natural elbow bend. Small body-height adjustments and shoulder
counter-rotation let the chest rock without folding the forelegs. The full loop
is checked at 240 Hz for elbow direction, soft flexion, stable contacts and bone
lengths. The focused comparison is `UmbreonSV/umbreon_idle_sway.mp4` in the private
research output. The five other added clips are unchanged.

The isolated retail Bite trace confirms Physical begins at the attacker camera
cut, from source frame zero at 30 keys/second, and resets to idle at the target
cut. The game's actor-owned `move_animations.bite` window is ticks 56 through 160,
ending at 161. The clip-owned `attack_camera_end_seconds` now limits the attacker
shot to source frame 51 (1.7 seconds), hiding the impact contortion at frame 52.
For Bite this cuts at action tick 158; damage and the native target-shot clock
stay at 161, holding its opening pose briefly before impact. The same clip limit
applies to every move using Physical and accounts for its playback rate.
This preserves the lunge and the source's off-camera reset without
editing the library clip. Camera tracking samples the same native chest pose as
the rendered model. Bite's actor-owned `attack_vfx_forward` places the stationary
jaws 2.3 world units ahead, aligned with the retargeted lunge. This is a visual
calibration for the SV body; the retail trace establishes animation timing and
camera cuts, not exact VFX attachment parity.

Damage plays all 149/30 seconds and uses the reaction-completion hold. Quick
Attack uses Physical at 0.75 times its library rate, from ticks 32 through 245. Its
own root travel replaces the procedural dash; afterimages sample the same clip,
rate and historical poses. The target camera begins at tick 168, before the
tick-246 reset. Quick Attack globally uses slowed body playback (shorter clips
stretch through impact), with attack sound/afterimages at 64, default target cut
at 176, and damage at 196. These Quick Attack/special bindings are authored choreography,
not newly measured retail timing. Source eye/expression material animations remain unmapped.

`tools/Verify-Umbreon-Battle.ps1` checks entry, lunge, reset, incoming damage,
recovery and handoff across runtime/editor, both aspects and all three APIs.
Its camera check independently reconstructs the native chest from the payload.
`verify_battle_model_sampling.py` checks the provider directly at time zero,
fractional time, the last frame and beyond the endpoint. Model-render ABI 5
distinguishes one-shot battle motions from looping idle, preventing an attack's
last pose from bleeding into its first frame. Stage matching game/provider DLLs.
For equal-time incoming recoil probes use `Verify-Battle-Camera-Time.ps1
-Case umbreon-damage -Moves bite -Rates 15,60,240 -SourceTicks 212,476,480,548`.
For first-turn Bite use source ticks 80,164,184,188: that replay includes the
24-tick trainer lead-in before action ticks 56,140,160,164.
