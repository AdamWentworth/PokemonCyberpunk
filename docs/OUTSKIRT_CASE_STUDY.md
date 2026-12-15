# Moving a stocked freezer without breaking the room

[Project overview](../README.md) · [Editing controls](EDITOR_SCENE_MODEL.md)

A display freezer looks like a single prop until someone wants to change one drink, dim one light or move the whole thing closer to the entrance. The editor has to support all three operations. The player also needs to get through the door afterward.

## Start with the objects a designer sees

An inventory of the Unreal Outskirt Stand map counted **630 interior actors**. The Phlosion station retained 630 editable rows. It kept the four camera zones, residents and sound, and used 41 rectangular lights and five spots. The [authoring audit](EDITOR_AUTHORING_AUDIT.md#what-the-reference-contains) records where the two representations differ.

The game owns the placement IDs, hierarchy, interaction rules and saved layout. The engine owns the editor host, rendering and geometry queries. That split lets a row of bottles share rendering work while a designer can still select one bottle behind a pane.

[![Three chilled displays with separate shelves, glass doors, handles, stock and light strips.](assets/station/display-lighting.png)](assets/station/display-lighting.png)

*The original lighting on Display Freezer 1 before the dimming trial. The cabinet has eight light actors attached beneath five emitting meshes.*

## Work from the smallest edit outward

| Intent | Editor action | What the test checked |
| --- | --- | --- |
| Select one drink | Hide guides with **G** and click a bottle. Shift-click to choose the pane instead. | A ray through the freezer returned the glass, bottle, cabinet and wall in depth order on both renderers. |
| Dim this cabinet | Open **Fixture Lights**, preview the change and save at 60% of the original intensity. | The eight lights on Freezer 1 changed. The other 629 placements were untouched. Undo, redo, reopen and Play preserved the expected values. |
| Move a whole display | Rotate Freezer 2 from 90° to 104° and move it beside the door on a disposable layout. | All 76 direct and 56 nested attachments moved together. The other 504 placements retained their transforms. |

The last row includes **48 drinks and eight lights** among the nested objects. A separate proposal test changed one light by 62.5 mm after planning the move. The old proposal failed without rewriting the layout. That matters when an external tool and a person are working in the same room.

[Pick through glass](EDITOR_SCENE_MODEL.md#pick-a-prop-behind-glass) · [Review the scene bridge test](../tools/verify_station_scene_bridge.py) · [Inspect the saved layout implementation](../src/game/field/StationLayout.cpp)

## Check the doorway in Play

[![Cutaway of the shop entrance. Collision outlines show the cabinet and the sweep of the door in the same view.](assets/station/door-clearance.png)](assets/station/door-clearance.png)

*An intentionally obstructed placement. **Frame Pair in Scene** brings both objects into view. The overlay changes the inspection view without saving the layout.*

The test held the same movement input from frame 7 to frame 156 and compared the player's final position with the unedited route. Direct3D 12 and Vulkan produced the same Walkthrough endpoints.

| Placement | Door warning | Distance from original endpoint |
| --- | --- | ---: |
| Original | No | 0 cm |
| Obstructed | Yes | 70.6 cm |
| Narrow corner | Yes | 19.2 cm |
| Entrance clear | No | 0 cm |

Clearing the doorway still left a conflict with a sign. The geometry check also flagged an intentional detail on the handle in every arrangement. Reviewing the named pair lets a designer distinguish an obstruction from an intentional contact. The test covers this short entry path. A complete walk through the aisle and back out is a separate usability check.

The [engine investigation](https://github.com/AdamWentworth/PhlosionEngine/blob/main/docs/engineering/placement.md) explains how the editor reduced the cost of that geometry check.

## Follow the change through the code

1. [StationScenePick.h](../src/editor/StationScenePick.h) handles scene selection. [StationLayoutEditor.cpp](../src/editor/StationLayoutEditor.cpp) connects edits to the game layout.
2. [StationCollisionPreview.h](../src/editor/StationCollisionPreview.h) prepares inspection geometry. [StationActorRuntime.cpp](../src/game/field/StationActorRuntime.cpp) supplies the actor behavior seen by the player.
3. [TestStationLayout.cpp](../tests/field/TestStationLayout.cpp) covers saved layout behavior. The [test plan](TEST_PLAN.md#check-the-furnished-main-station) separates portable tests from checks that need the prepared game.

## Capture notes

The images are unchanged 1280 × 720 Direct3D 12 captures from the 14 December 2026 station trials. They show the Phlosion version of Outskirt Stand. The public engine sample uses a separate scene.

The measurements cover the scripted route. A designer still has to judge whether the controls feel natural.
