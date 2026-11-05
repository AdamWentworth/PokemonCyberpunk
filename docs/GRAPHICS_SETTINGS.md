# Graphics settings

Open **Graphics** in the Outskirt game viewport, press **F10**, or press the
controller's **right stick**. In the editor, **Game / Graphics settings** opens
the same panel. The panel pauses gameplay and consumes its input. Use arrows /
D-pad to select and adjust, Enter / A to choose, or mouse; Escape / B cancels.

Changes stay pending until **Apply** saves them. **Cancel** discards pending
changes; **Defaults** selects Medium and High textures but still requires Apply.
A modified combination is **Custom**. Presets keep the independently selected
texture detail. Texture detail and filtering take effect after restarting the
game/editor; all other controls apply live. The panel reports save errors and
restart requirements. Stop/reset or changing the editor scene closes the panel
without discarding applied settings.

Preferences live in %LOCALAPPDATA%/PokemonCyberpunk/settings/graphics.json
on Windows. Missing, oversized, malformed or unsupported files use Medium and
show a message; only an explicit Apply replaces the file. Saves replace the
old file atomically. CYBERPUNK_GRAPHICS_SETTINGS_PATH relocates the file for
isolated verification. Linux has an XDG path implementation but is not qualified
by the Windows evidence.

An explicit runtime --quality=low|medium|high|ultra or launcher
-GraphicsQuality overrides saved effects for that launch. The default launcher
respects saved preferences. Precedence is command line, CYBERPUNK_GRAPHICS_QUALITY,
legacy CYBERPUNK_REFLECTION_QUALITY, saved file, then Medium. Overrides do not
rewrite preferences unless the user chooses Apply.

| Control | Meaning |
| --- | --- |
| Screen reflections | Off, or the Low/Medium/High/Ultra temporal reflection budgets |
| Local light shadows | Off, 512px with 2/3 updates, or 1024px with 5 updates |
| Sun and moon shadows | Independent qualified cascade/filter budgets |
| Volumetric fog / clouds | Off, or independent volume/cloud sampling budgets |
| Contact shading | Off, or independent AO sampling/reconstruction budgets |
| Indirect light / environment reflection updates | Work scheduled per frame; low remains illuminated |
| Vegetation / object detail | Existing mesh/billboard/distance and persistent rock LOD budgets |
| Rain impact lighting | Projected splash lighting budget; preserves impact types and puddle rings |
| Light glow | Bloom Off/On |
| Texture detail | Low/Medium/High discard 2/1/0 top material mips; packed masks/lookups stay intact |
| Texture filtering | 1x trilinear, 4x/8x/16x anisotropic, capped by device support |

Weather intensity, time of day and wind remain world state. Low does not turn
off temporal reconstruction, falling rain, direct/indirect lighting or probes.
The controls belong to the game; generic rendering/resource controls belong to
PhlosionEngine. Current supported raster settings are the fixed Q1-Q8 scope,
not all retail options, ray tracing, upscalers, or matching retail FPS.
