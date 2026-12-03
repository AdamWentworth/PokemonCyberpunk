#pragma once
#include "game/field/StationLayout.h"
#include "engine/editor/EditorAssetPlacement.h"
#include "engine/editor/EditorProjectPlugin.h"
#include <span>

namespace cyberpunk::editor {
class StationLayoutEditor {
public:
    void bind(const std::string& path);
    bool available() const { return !path_.empty(); }
    std::size_t count() const { return available()?draft_.boundary.size()+draft_.markerPosts.size()+2:0; }
    engine::editor::EditorProjectLayoutObject object(std::size_t) const;
    bool preview(const engine::editor::EditorProjectLayoutEdit&,std::string*);
    bool stageBatch(std::span<const engine::editor::EditorProjectLayoutEdit>,std::string*);
    bool stageMarkerPost(std::string* created,std::string* error,std::optional<glm::vec2> position=std::nullopt);
    bool hasDraft() const { return available() && draft_!=saved_; }
    bool savesTo(const std::string& path) const { return available() && path_==path; }
    bool commit(std::string*);
    void cancel() { draft_=saved_; }
    bool reset(const char*,std::string*);
    bool insert(const char*,std::string*,std::string*);
    bool remove(const char*,std::string*);
    bool undo(std::string*);
    bool redo(std::string*);
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    void project(const glm::mat4&,int width,int height);
    std::optional<glm::vec2> dropPosition(const engine::editor::EditorSceneAssetDrop&) const;
    void drawGuides(IRenderBackend&,const glm::mat4&,int width,int height) const;
    bool overlay=true,planView=true;
    const field::StationLayout& draft() const { return draft_; }
    const field::StationLayout* postsDraft() const {
        return available() && (draft_.boundary!=saved_.boundary || draft_.markerPosts!=saved_.markerPosts)
            ? &draft_ : nullptr;
    }
private:
    bool persist(const field::StationLayout&,std::string*);
    std::size_t index(const std::string&) const;
    std::string path_,disk_;
    field::StationLayout saved_,draft_,initial_;
    std::vector<field::StationLayout> undo_,redo_;
    glm::mat4 vp_{1};int width_=0,height_=0;
};
}
