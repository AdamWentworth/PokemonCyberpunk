# Rendering Outskirt Stand

[Game roadmap](ROADMAP.md) · [Graphics controls](GRAPHICS_SETTINGS.md) · [Test plan](TEST_PLAN.md)

## What the game supplies

The station supplies placement, fixture intensities, surface material data, character poses and the time and weather schedule. Phlosion Engine supplies the renderer, shading, temporal reconstruction and general scene queries. Keep current and previous poses consistent across field and battle. Preserve surface-specific rain impacts and rings on actual puddles when changing the renderer.

The Windows game supports Direct3D 12 and Vulkan. Linux uses Vulkan. Match the camera, scene, preset, weather, time of day and route when comparing renderers. A source-only CI run cannot judge the result.

## Current checks

| Question | Evidence to collect |
| --- | --- |
| Does play stay smooth near dense stock and lights? | Follow the [furnished room route](TEST_PLAN.md#check-frame-pacing-at-the-freezer-and-market-island). Record CPU work, GPU time and waits separately. Change one of fixture count, stock density or active residents at a time. |
| Do the field and battle present the same station? | From the entrance, start the Willie encounter and let the battle camera orbit. Check the storefront contents through the glass and whether the fuel canopy blocks either trainer. Both views need review after the December captures. |
| Does Wes retain a clear silhouette in motion? | Use the [hair contact replay](TEST_PLAN.md#hair-contact-replay) and [repeatable model checks](WES_DETAIL.md). Sample the full throwing motion and the return to close detail, including gusts. |
| Do weather effects remain attached to their surfaces? | Check clear, rainy and dusty conditions outside and inside. Look for rain through the ceiling, ripples on dry ground and missing effects during a sandstorm. Use [the weather guidance](RAIN_QUALITY_ROADMAP.md). |

## Limits of existing evidence

The December 2026 Wes study found that a handful of still poses missed an interval of collar contact during a gust. The player and ally trainer share the [hair settings](../config/characters/wes_hair_guides.json). Fit collision guides to each new export and repeat the movement test before accepting the replacement.

The [station editing trial](OUTSKIRT_CASE_STUDY.md) measured a particular doorway and cabinet. The [rain study](RAIN_CPU_PERFORMANCE.md) measured one preparation step. Neither establishes a frame-rate guarantee for a full town. Use the [scaling checks](TEST_PLAN.md#measure-furniture-and-residents) before extending the same costs to a denser location.
