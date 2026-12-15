# Preparing rain impacts once per frame

[Rendering roadmap](VERTICAL_SLICE_RENDERING_ROADMAP.md) · [Weather checks](RAIN_QUALITY_ROADMAP.md)

## What changed

Rain placement and shoreline probes were repeatedly reading the same environment switches. Preparing the water query once per presentation let every probe reuse those settings. A changed switch takes effect on the next presentation. The comparison kept the probe arithmetic, drop and splash counts, puddle rings, lighting shaders and resolution fixed.

## October 2026 comparison

The Windows trial used an RTX 2060 SUPER, native 1920 × 1080 and Medium settings. The wet and dry routes used the same overcast night. The wet trial pooled 280 frames in before, after, after, before order. The dry trial used 140 frames. Captures and readbacks ran separately from timing.

| Wet scene, milliseconds | Direct3D 12 before → after | Vulkan before → after |
| --- | ---: | ---: |
| CPU rain preparation | 8.478 → 0.589 | 8.604 → 0.668 |
| CPU whole frame, mean including waits | 23.363 → 21.052 | 23.826 → 22.367 |
| CPU whole frame, 99th percentile | 38.347 → 39.363 | 40.613 → 43.701 |
| GPU whole frame | 20.863 → 20.272 | 22.062 → 22.154 |

Preparation time fell by 93.1% on Direct3D 12 and 92.2% on Vulkan. The slowest frames still need attention. GPU time changed little on either API.

## What the trial establishes

The weather state matched across the validation captures. Four Direct3D 12 cases exceeded the one-byte image tolerance, with differences of up to 6 out of 255 on at most 599 pixels in a frame. The Vulkan captures stayed within tolerance. These short trials cover one card and one preset. Repeat the [frame pacing check](TEST_PLAN.md#check-frame-pacing-at-the-freezer-and-market-island) before drawing conclusions about sustained performance.
