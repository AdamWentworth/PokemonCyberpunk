# Phlosion game roadmap

[Development guide](README.md) · [Design direction](design/VISION.md) · [Technical decisions](MAINTAINABILITY_ROADMAP.md)

Outskirt Stand is the working level for testing the editor and the game together. The next milestone is to make that level easier to edit and smoother to play. The [game design](design/VISION.md) describes the longer-term plan for Orre and Shadow Pokémon.

## Edit the furnished room

Use the [Unreal layout comparison](EDITOR_SCENE_MODEL.md#outliner-correspondence-with-the-unreal-outskirt-map) to decide what belongs in the editor. A designer needs to pick a bottle through glass, dim a fixture independently and move an entire display. The renderer can group identical meshes without changing the identity of the selected object.

1. [Stock a shelf](EDITOR_SCENE_MODEL.md#stock-a-shelf), correct a selection through the glass and adjust the lights. Count mis-selections and record any step that still needs an external edit.
2. Move the cabinet near the entrance. Verify that nested stock and lights follow it. Check undo, redo, save, reopen and Play on a disposable layout.
3. [Repeat the doorway check](OUTSKIRT_CASE_STUDY.md#check-the-doorway-in-play) in both directions. Continue through the aisle and back outside. The original trial measured only the entrance.

Keep the recovered reference intact. Use Rebuild for isolated authoring trials. A future automated editing tool should propose the same changes a designer can inspect and undo, with a check that the layout has not changed since the proposal.

## Keep the game responsive

Measure the furnished room before increasing its population. [Separate repeated furniture from animated residents](TEST_PLAN.md#measure-furniture-and-residents), then compare the same camera and route in the runtime and editor. Report the frequency and length of consecutive slow frames as well as the median. See the [rendering roadmap](VERTICAL_SLICE_RENDERING_ROADMAP.md) for the current visual checks.

## Make the workflow repeatable

Use [a fresh checkout](ENVIRONMENT_ASSETS.md#restore-the-game) to prove that new content has a complete catalog entry. Compare each new Wes export against the same [detail and motion checks](WES_DETAIL.md#fit-another-model-from-the-same-pipeline). Derive the measurements from the new model.

A useful next authoring test is a second encounter with different characters and one complete move. A designer should be able to change its camera, animation, sound and effect timing, reopen it and play through it. Larger locations and denser crowds depend on that workflow. The [authoring audit](EDITOR_AUTHORING_AUDIT.md#manual-authoring-priorities) tracks the missing controls.
