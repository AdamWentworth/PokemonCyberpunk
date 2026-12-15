# Weather and wet surfaces

[Rendering roadmap](VERTICAL_SLICE_RENDERING_ROADMAP.md) · [Environment presets](PROJECT_GUIDE.md#environment-and-weather-presets) · [Recording credits](../content/audio/weather/README.md)

The sky, wind, precipitation and ground wetness share a world state. The scene owns its clock and weather schedule. The player can change those settings during review. Test the transitions as well as a fixed time of day.

## What to preserve

- Move from midday through sunset to night. Check shadows and the balance between the sky and the station lights before changing exposure.
- Compare the pavement, bare soil and puddles in the same storm. Drop impacts should follow the material. Rings should stay on water. Check the same spots as the ground dries.
- Enter the bar and leave it again. Check the shelter boundary, changes in sound and the view through the windows. Repeat during a sandstorm to check readability.
- Start a battle in the same conditions. Check the actors, move effects and camera transitions. Weather presentation and combat rules have separate owners.

Use the [surface tests](../tests/environment/TestWeatherSurfaces.cpp), [acoustics tests](../tests/environment/TestWeatherAcoustics.cpp) and [weather controls tests](../tests/environment/TestWeatherControls.cpp) before visual review. Keep the comparison inputs fixed when reporting frame costs. The [October measurements](RAIN_CPU_PERFORMANCE.md) show why CPU and GPU results need separate budgets.

## Separate authoring inputs

A prepared checkout uses [pinned publications](ENVIRONMENT_ASSETS.md#restore-the-game). The [Unreal reference capture](agent-work/rain-quality/REFERENCE.md) and the [alternate rain audio recipe](agent-work/rain-quality/R7_AUDIO_IMPLEMENTATION.md) are independent authoring tasks. Both need separately supplied inputs.
