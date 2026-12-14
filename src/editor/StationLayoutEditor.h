#pragma once

#include <functional>
#include "game/field/StationLayout.h"
#include "engine/editor/EditorAssetPlacement.h"
#include "engine/editor/EditorFixtureLights.h"
#include "engine/editor/EditorFoliage.h"
#include "engine/editor/EditorMeshTint.h"
#include "engine/editor/EditorModeling.h"
#include "engine/editor/EditorProjectPlugin.h"
#include "engine/editor/EditorSharedProperties.h"
#include "engine/editor/EditorSceneAttachments.h"
#include "engine/editor/EditorSceneTransforms.h"
#include <span>

namespace cyberpunk::field {
struct CourseBox;
struct OutskirtEncounterScene;
}

namespace cyberpunk::editor {
inline constexpr char landscapeId[]="outskirt/authored-landscape";
inline constexpr char playerStartId[]="outskirt/player-start";

inline engine::editor::EditorProjectCommandField residentIdleOffset(float seconds) {
    return {.id="idle-offset",.displayName="Idle offset (s)",.kind=engine::editor::EditorProjectCommandFieldKind::Float,
        .defaultFloat=seconds,.minimumFloat=0,.maximumFloat=60,.stepFloat=.05f};
}

struct ForecourtDressing {
    glm::vec2 center{4,-5}, size{35,38};
    unsigned count=12, seed=2026;
};

class StationLayoutEditor {
public:
    void bind(const std::string& path);
    bool available() const { return !path_.empty(); }
    std::size_t count() const {
        return available()?draft_.boundary.size()+draft_.props.size()+draft_.actors.size()+(draft_.authoredOnly?0:2):0;
    }
    engine::editor::EditorProjectLayoutObject object(std::size_t) const;
    engine::editor::EditorProjectLayoutObject playerStartObject() const;
    bool preview(const engine::editor::EditorProjectLayoutEdit&,std::string*);
    bool stageBatch(std::span<const engine::editor::EditorProjectLayoutEdit>,std::string*);
    bool stageProp(std::string* created,std::string* error,std::optional<glm::vec2> position=std::nullopt,
        field::StationPropKind kind=field::StationPropKind::MarkerPost);
    bool stageActor(const field::StationActorPreset&,std::optional<glm::vec2>,std::string*,std::string*);
    const field::StationActor* actor(std::string_view) const;
    std::vector<engine::editor::EditorProjectCommandField> actorFields(std::string_view) const;
    bool stageActorPrefab(std::string_view prefab,std::span<const field::StationActor> defaults,
        std::optional<glm::vec2> position,std::string* created,std::string* error);
    bool inspectMeshTint(engine::editor::MeshTintTargets,engine::editor::MeshTintSelection&,
                         std::optional<std::uint32_t> slot=std::nullopt) const;
    bool stageMeshMaterial(engine::editor::MeshTintTargets,std::uint32_t slot,
                           const std::optional<field::StationMaterialOverride>&,std::string* error);
    bool stageMeshTint(engine::editor::MeshTintTargets,const engine::editor::MeshTintEdit&,std::string* error,
                       std::optional<std::uint32_t> slot=std::nullopt);
    bool stageActorLink(std::string_view actor,std::string_view key,std::string_view value,std::string* error);
    bool stageSharedProperties(const char*,std::span<const engine::editor::SharedPropertyChange>,
                               std::vector<std::string>& affected,std::string*);
    bool stageActorField(std::string_view,const engine::editor::EditorProjectCommandValue&,std::string*);
    bool stageActorName(const engine::editor::EditorProjectLayoutObjectCommand&,std::string*);
    bool stagePlayerStartYaw(float,std::string*);
    bool stageCharacterOverride(bool player, std::string_view id, float value, std::string* error);
    bool stageResetCharacterOverrides(bool player, std::string* error);
    bool previewDressing(const ForecourtDressing&,std::span<const field::CourseBox>,
                         std::string* error);
    std::size_t dressingPreviewCount() const;
    bool hasDraft() const { return available() && draft_!=saved_; }
    bool onlyPropsChanged() const;
    bool onlyActorsChanged() const;
    struct MaterialSources {
        std::vector<std::string> added,removed;
    };
    bool canReuseActorState(std::span<const field::StationActor> current,MaterialSources* changes=nullptr) const;
    bool canReuseStaticMeshes(std::span<const field::StationActor> current, std::string_view preparedImport={}) const;
    bool onlyLandscapeChanged() const;
    bool onlyMeshPaintChanged() const;
    bool stageLandscape(std::optional<engine::scene::LandscapeTerrain>,std::string*);
    bool stageLandscapePlan(const engine::editor::EditorLandscapePlan&,std::string*,
        const std::function<void(engine::scene::LandscapeTerrain&)>& assignMaterial = {});
    bool previewLandscapeStroke(const engine::editor::EditorLandscapeStroke&,std::string*);
    void endLandscapeStroke();
    void cancelLandscapeStroke();
    bool previewFoliageStroke(const engine::editor::EditorFoliageStroke&,std::span<const field::CourseBox>,std::string*);
    void endFoliageStroke();
    void cancelFoliageStroke();
    bool beginMeshPaint(std::string*);
    void paintMesh(engine::scene::MeshPaintStamp,bool erase);
    void leaveMeshPaint();
    void endMeshPaint();
    void cancelMeshPaint();
    bool previewModeling(const engine::editor::EditorModelingStroke&,std::string*);
    bool finishModeling(std::string* created,std::string* error);
    void clearModeling(bool cancelStroke);
    void drawModelingGuide(IRenderBackend&,const glm::mat4&,int width,int height) const;
    bool savesTo(const std::string& path) const { return available() && path_==path; }
    bool commit(std::string*);
    void cancel() { draft_=saved_;change_=Change::Edit;endLandscapeStroke();endFoliageStroke();clearModeling(true);endMeshPaint(); }
    bool stageReset(const char*,std::string*);
    bool stageDuplicate(const char*,std::string*,std::string*);
    std::uint32_t repeatLimit(const char* const* ids,std::size_t count) const;
    bool stageRepeat(const engine::editor::EditorSceneRepeat&,std::vector<std::string>* created,std::string* error);
    std::vector<engine::editor::SceneFixtureLight> fixtureLights() const;
    bool stageFixtureLights(std::span<const engine::editor::SceneFixtureLightEdit>,std::string*);
    bool inspectAttachments(engine::editor::SceneAttachmentIds,engine::editor::SceneAttachmentSelection*,std::string*) const;
    bool stageAttachments(engine::editor::SceneAttachmentIds,const engine::editor::SceneAttachmentSelection&,
                          const char* parent,std::string*);
    bool stageFolderMove(const engine::editor::EditorProjectLayoutObjectCommand&,std::string*);
    bool stageRemove(const char*,std::string*);
    bool stageRemove(std::span<const char* const>,std::string*);
    bool stageHistory(bool redo,std::string*);
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    const glm::mat4& sceneProjection() const { return vp_; }
    void project(const glm::mat4&,int width,int height);
    void projectHandle(engine::editor::EditorProjectLayoutObject&) const;
    std::optional<std::pair<glm::vec3,glm::vec3>> viewportSegment(const engine::editor::EditorSceneAssetDrop&) const;
    std::optional<glm::vec2> dropPosition(const engine::editor::EditorSceneAssetDrop&) const;
    void drawGuides(IRenderBackend&,const glm::mat4&,int width,int height,const field::OutskirtEncounterScene&) const;
    bool overlay=true,planView=true;
    const field::StationLayout& draft() const { return draft_; }
    const field::StationLayout* propsDraft() const {
        return available() && (draft_.boundary!=saved_.boundary || draft_.props!=saved_.props)
            ? &draft_ : nullptr;
    }
private:
    enum class Change { Edit,Dressing,Undo,Redo };
    void requireCleanDraft() const;
    void foliageDab(glm::vec2,const engine::editor::EditorFoliageBrush&,std::span<const field::CourseBox>);
    bool persist(const field::StationLayout&,std::string*);
    std::size_t index(const std::string&) const;
    std::string path_,disk_,initialText_;
    std::vector<std::string> actorRows_;
    field::StationLayout saved_,draft_,initial_;
    std::vector<field::StationLayout> undo_,redo_;
    Change change_=Change::Edit;
    std::optional<glm::vec2> landscapeBrushCenter_, landscapeLastDab_;
    float landscapeBrushRadius_=0, landscapeFlattenHeight_=0;
    std::optional<glm::vec2> foliageBrushCenter_, foliageLastDab_;
    float foliageRadius_=0;
    bool foliageStrokeActive_=false, foliageErasing_=false;
    std::optional<glm::vec2> modelingStart_;
    std::optional<engine::editor::EditorModelingFootprint> modelingPreview_;
    engine::editor::EditorModelingBrush modelingBrush_;
    bool meshPaintActive_=false;
    std::optional<engine::scene::MeshPaintStamp> lastPaintDab_;
    glm::mat4 vp_{1};int width_=0,height_=0;
};
}
