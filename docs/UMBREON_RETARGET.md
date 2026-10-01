# Umbreon Colosseum animations

Select **0197_Umbreon_SV_Colosseum** in the editor Assets panel. This separate
Character Prefab retains the original SV model/materials and all 77 original
clips, plus Idle, Physical, Damage, Faint, Special_A and Special_B at indices
77–82. Their names start with `GC_Umbreon_`.

`config/assets/umbreon_colosseum_package.json` pins the package. Restore it with
`tools/Restore-Pokemon-Models.ps1 -Apply`; check it with
`py -3.13 tools/verify_umbreon_retarget.py`. Verification covers original IR and
payload bytes, identical cooked mesh/skin/material payloads, all original clips,
new track invariants and publication hashes. The catalog now has 580 Pokemon
prefabs: 570 mounted Autochess assets, eight originals, and regular Umbreon and
Espeon derivatives. The shiny originals remain unchanged.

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
ending at 161. This preserves the lunge and the source's off-camera reset without
editing the library clip. Camera tracking samples the same native chest pose as
the rendered model. Bite's actor-owned `attack_vfx_forward` places the stationary
jaws 2.3 world units ahead, aligned with the retargeted lunge. This is a visual
calibration for the SV body; the retail trace establishes animation timing and
camera cuts, not exact VFX attachment parity.

Damage plays all 149/30 seconds and uses the reaction-completion hold. Quick
Attack uses Physical at twice its library rate, from ticks 32 through 111. Its
own root travel replaces the procedural dash; afterimages sample the same clip,
rate and historical poses. The target camera begins at tick 92, before the
tick-112 reset. These Quick Attack/special bindings are authored choreography,
not newly measured retail timing. Source eye/material animations remain unmapped.

`tools/Verify-Umbreon-Battle.ps1` checks entry, lunge, reset, incoming damage,
recovery and handoff across runtime/editor, both aspects and all three APIs.
Its camera check independently reconstructs the native chest from the payload.
`verify_battle_model_sampling.py` checks the provider directly at time zero,
fractional time, the last frame and beyond the endpoint. Model-render ABI 4
distinguishes one-shot battle motions from looping idle, preventing an attack's
last pose from bleeding into its first frame. Stage matching game/provider DLLs.
For equal-time incoming recoil probes use `Verify-Battle-Camera-Time.ps1
-Case umbreon-damage -Moves bite -Rates 15,60,240 -SourceTicks 212,476,480,548`.
For first-turn Bite use source ticks 80,164,184,188: that replay includes the
24-tick trainer lead-in before action ticks 56,140,160,164.
