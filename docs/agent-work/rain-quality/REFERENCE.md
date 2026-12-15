# Optional Unreal weather reference

[Weather checks](../../RAIN_QUALITY_ROADMAP.md)

The [capture tool](../../../tools/Capture-UnrealRainReference.ps1) expects the JRH89 [UE-WeatherSystem v1 project](https://github.com/JRH89/UE-WeatherSystem/releases/tag/v1) and a compatible Unreal editor installation. The prepared game runs independently of this reference.

Supply the original `WeatherSystem.zip` and the prepared `unreal-project/WeatherSystem.uproject` beneath the same output directory. Use `-OutputRoot` for that directory and `-EngineRoot` for the Unreal installation. The tool checks the pinned archive hash before it starts capture. Use either `-Inspect` or `-Motion` for a single run.

Keep the source project, original archive and generated captures outside version control.
