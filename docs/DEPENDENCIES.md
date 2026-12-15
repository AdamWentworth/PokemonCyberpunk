# Reproducible source dependencies

`dependencies.lock.json` pins PhlosionEngine, PokemonModelSupport and VFXLibrary
to immutable commits. It contains no game assets. Normal development continues
to use sibling checkouts and permits local changes. Every CMake configure writes
the expected and actual revisions, paths and dirty state to the build directory's
`dependency-revisions.txt`. Reconfigure before recording qualification evidence.

For qualification, pass `-DCYBERPUNK_REQUIRE_LOCKED_DEPENDENCIES=ON`. Configuration
then rejects missing, dirty or mismatched dependency checkouts. Do not change pins
to make a failed check disappear: commit and qualify the intended shared changes,
then update the lock together with the consuming game.

To test with local VFX edits in progress, point a separate build directory
at a clean checkout of the pinned VFXLibrary revision. Pass
`-DPHLOSION_VFX_LIBRARY_SOURCE_DIR=<clean-checkout>` alongside the strict
option above. Pass the same path as `-VfxLibraryRoot` to `Launch-Editor.ps1`
and `Verify-Outskirt-Encounter.ps1`. A dirty checkout can fail
`CyberpunkMoveSequencePackages` even in a normal development build because
the game verifies the exact package hashes. Keep the original checkout and
the game’s asset hashes intact during this comparison.

Before sharing an updated game lock, make the pinned engine revision
available to other machines through the repository or a dependency bundle.

## Continuous integration

The [Windows workflow](../.github/workflows/ci.yml) builds the game and editor plugin on pushes to the main repository’s `master` branch. Maintainers can also start a run manually on that branch. It does not run on pull requests. The job has read access to repository contents and checks out the three revisions in [the dependency lock](../dependencies.lock.json).

The model support and effects libraries are private. Each checkout receives its own SSH key from GitHub Actions secrets, with credential persistence disabled. Forks need separate access to build locally. Do not commit dependency bundles, credentials or private game packages.

The portable test suite covers game logic and editor contracts without a game asset depot. Add `-DCYBERPUNK_ENABLE_PRIVATE_TESTS=OFF` to the strict configuration below for the same scope. Run the [prepared game checks](TEST_PLAN.md#current-windows-checks) separately for graphics, private content and interaction.

## Audio in the repository

[Weather recordings and credits](../content/audio/weather/README.md) accompany the distributed loops. The door effect at `content/audio/actors/hinge.wav` uses damped tones and filtered noise to produce the latch and squeak. It is a synthesized mono, 48 kHz, 16-bit PCM sound lasting 460 ms.

## Restore on another Windows machine

Use the standard layout, with this game at `<Projects>/Games/PokemonCyberpunk`.
For the Visual Studio 2026 commands below, install Git, CMake 4.2 or newer,
Visual Studio 2026 C++ tools, the Windows SDK, PowerShell 7, Python 3.13 and
vcpkg. Set `VCPKG_ROOT`. The engine's `vcpkg.json` supplies the package
baseline, version overrides, Vulkan headers and loader. With those packages
available, a separate Vulkan SDK is optional. Running the editor also needs
the [engine's shared Qt kit](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/DEVELOPMENT.md#qt-widgets-editor)
and a compatible graphics driver.

When all three locked revisions are available on GitHub, authenticate Git with an
account that can read PokemonModelSupport and VFXLibrary, then restore directly:

```powershell
.\tools\Dependencies.ps1 -Action Restore
```

For an offline handoff, export the committed dependencies on the source machine:

```powershell
.\tools\Dependencies.ps1 -Action Export -BundleDirectory .\artifacts\dependency-handoff
```

Transfer that directory with the matching game checkout. Bundles include committed
Git history, never local edits, ignored files or private content outside Git. On
the destination machine:

```powershell
.\tools\Dependencies.ps1 -Action Restore -BundleDirectory C:\Transfer\dependency-handoff
.\tools\Dependencies.ps1 -Action Check
py -3.13 tools/game_assets.py restore
$engine = (Resolve-Path ..\..\Phlosion\PhlosionEngine).Path
cmake -S . -B build -G 'Visual Studio 18 2026' -A x64 `
  "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" `
  "-DVCPKG_MANIFEST_DIR=$engine" `
  -DCYBERPUNK_REQUIRE_LOCKED_DEPENDENCIES=ON
cmake --build build --config RelWithDebInfo
ctest --test-dir build -C RelWithDebInfo --output-on-failure
```

Restore creates only missing checkouts, at detached locked revisions. Existing
checkouts must already be clean and match; the script never resets or deletes
them. Use `-ProjectsRoot <directory>` for an isolated source set. A bundle is
preferred when supplied; otherwise Restore uses the lock's remote URL. No
publishing is performed by the restoration script.

For nonstandard locations, CMake accepts `PHLOSION_ENGINE_ROOT`,
`POKEMON_MODEL_SUPPORT_SOURCE_DIR` and `PHLOSION_VFX_LIBRARY_SOURCE_DIR`; strict
checking applies to those actual paths. The standard editor launcher still uses
the sibling layout. Configure the local Qt editor once from the engine
checkout using the same vcpkg setup and your shared MSVC Qt kit.

```powershell
cmake --preset vs2026-qt -DQt6_ROOT=C:/Qt/6.8.3/msvc2022_64
```

The `-LegacyEditor` launcher option uses the separate ImGui build directory.

```powershell
cmake -S $engine -B "$engine/build-presentation" -G 'Visual Studio 18 2026' -A x64 `
  "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" `
  -DPHLOSION_BUILD_EDITOR=ON -DPHLOSION_BUILD_SCENE_FIXTURE=ON
```

Private models, scenes, fonts, HUD art and research publications remain separate
inputs. Use the [full asset restore](ENVIRONMENT_ASSETS.md#restore-the-game)
before configuring private tests. Source-only builds can skip that step with
`-DCYBERPUNK_ENABLE_PRIVATE_TESTS=OFF`. This source lock does not provision Visual Studio/SDKs
or claim a fully packaged game distribution.

## Open a prepared checkout on Linux

Build the [Phlosion Qt editor](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/DEVELOPMENT.md)
and configure this game with the same Linux toolchain and build configuration.
For a Ninja build configured as `RelWithDebInfo`, stage the game editor modules,
both battle adapters, and the standalone runtime into `.phlosion/editor/RelWithDebInfo`:

```bash
cmake --build build-linux --target CyberpunkStageEditorModules
```

Restore the prepared publications described in the preview qualification guide.
The launcher uses `.phlosion/colosseum-runtime/v1` and
`.phlosion/outskirt-station/v1`. The battle arrival also needs the model in
`config/assets/battle_pokeball.json`. Set `PHLOSION_BATTLE_CAST_ROOT` and
`PHLOSION_FIELD_UI_ROOT` to your prepared battle and menu assets, or place them
in `.phlosion/battle-cast` and `.phlosion/field-ui`. For a VFXLibrary checkout
outside the standard sibling layout, set `PHLOSION_VFX_LIBRARY_ROOT`.

Start the editor with these variables and choose `phlosion.project.json` in the
project picker. To run the same setup in a terminal with the editor output
visible, use:

```bash
./tools/Launch-QtEditor.sh --editor-executable /path/to/PhlosionQtEditor \
  --configuration RelWithDebInfo --state-directory "$HOME/.local/share/PhlosionQt" --foreground
```

Project-picker launches record the child process output in
`cyberpunk-launch-*.log` under the editor state directory.
Use **Play > Outskirt Stand** to start the staged standalone game with the
editor's active renderer and the launcher's prepared asset environment.

## Export an Outskirt review build

Open the project through the Phlosion picker or `Launch-Editor.ps1`. In
**Outskirt Stand**, choose **Play > Export Review Build…** and give the new
folder a name. In that menu, **Open Review Folder** opens the result. On
Windows, run **Play Outskirt Stand.cmd** inside it. On Linux, run
`"./Play Outskirt Stand.sh"` from the exported folder. The Linux launcher uses
Vulkan and needs a system Vulkan loader, an installed driver, and X11.

The review includes the station layout saved when the exporter starts. For a
VFXLibrary checkout, the editor export reads the revision in
`dependencies.lock.json` from local Git. **Play Output** shows the asset checks
and the final folder. **Cancel Review Export** discards an in-progress export.

For a Windows terminal export, prepare the bindings with a pinned VFX directory.

```powershell
.\tools\Launch-Editor.ps1 -SkipBuild -VfxLibraryRoot $pinnedVfx `
  -ExportPreparedEnvironment .phlosion/editor/outskirt-review.json
py -3.13 tools/export_outskirt_review.py export `
  --environment .phlosion/editor/outskirt-review.json --output artifacts/outskirt-review
```

On Linux, `CyberpunkStageEditorModules` also stages the standalone review
runtime. Prepare the bindings with `tools/launch_qt_editor.py` and the pinned
VFX directory.

```bash
PHLOSION_VFX_LIBRARY_ROOT="$pinned_vfx" python3 tools/launch_qt_editor.py --configuration RelWithDebInfo \
  --export-environment .phlosion/editor/outskirt-review.json
python3 tools/export_outskirt_review.py export \
  --environment .phlosion/editor/outskirt-review.json --output artifacts/outskirt-review
```

The launcher starts the included runtime with the saved station
layout and prepared field and battle assets. For a terminal export of a
different saved copy of the station layout, pass its path with `--layout`.
The exporter verifies the prepared assets and battle effect bindings. It
includes the native models used by the encounter. When the prepared engine
includes the cooked asset inspector, it also limits shared textures to those
verified against the models. Older engine builds retain the full shared
texture directory.
Run `tools/export_outskirt_review.py verify artifacts/outskirt-review` with the
platform's Python launcher to check the SHA-256 inventory after copying.

To exercise a relocated copy on D3D12 and Vulkan, run the verifier from the
game checkout with a new evidence directory.

```powershell
.\tools\Verify-Outskirt-Review.ps1 -Package artifacts/outskirt-review `
  -OutputRoot .phlosion/agent-work/outskirt-review-verification
```

It checks the saved field layout, the party summary model, entry into the
trainer battle, and Bite's damage effect. Captures, runtime state, and logs
are saved under `-OutputRoot`.

## Prepare the scene bridge

Use the same prepared publications and editor modules for the terminal scene
tool and the Qt viewport. Export the project's environment without opening
the editor.

```powershell
.\tools\Launch-Editor.ps1 -Configuration RelWithDebInfo -SkipBuild -ExportPreparedEnvironment .phlosion/editor/scene-mcp.json
```

```bash
python3 tools/launch_qt_editor.py --configuration RelWithDebInfo \
  --export-environment .phlosion/editor/scene-mcp.json
```

The export includes a location catalog beside the environment JSON. Pass
absolute paths to both `--project=<checkout>/phlosion.project.json` and
`--environment-file=<checkout>/.phlosion/editor/scene-mcp.json` when
configuring the [Phlosion scene bridge](https://github.com/AdamWentworth/PhlosionEngine/blob/main/tools/scene_mcp/README.md).
Use `--scene=fixture/scene` for the authored station or
`--scene=outskirt/colosseum` for the reference. Supply the built
`PhlosionSceneEdit` tool and, for images, the built `PhlosionQtEditor`.
