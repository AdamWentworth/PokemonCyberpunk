# Alternate rain audio

[Weather checks](../../RAIN_QUALITY_ROADMAP.md) · [Asset restoration](../../ENVIRONMENT_ASSETS.md#restore-the-game)

For normal setup, use `py -3.13 tools/game_assets.py restore`. The dependency list includes the prepared alternate rain publication.

For an authoring pass, the [preparation tool](../../../tools/Prepare-Rain-Audio.py) needs the seven private source recordings, the pinned VFXLibrary checkout and FFmpeg. Pass `--source-dir` for the recording folder and `--library` for the checkout. Use `--output` for a separate working directory when comparing an existing publication.

If validation reports a different recording, compare the source export and the library revision with the recorded inputs. A missing or changed file needs to be recovered from the private depot. Keep the source audio and composite files outside Git.
