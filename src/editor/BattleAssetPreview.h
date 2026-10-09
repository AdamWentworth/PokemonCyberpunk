#pragma once

#include "engine/editor/EditorProjectPlugin.h"
#include "engine/render/gltf/GltfSceneRenderer.h"
#include "engine/vfx/portable/PortableEffect.h"
#include "editor/ColosseumMaterialColors.h"

#include <filesystem>
#include <span>
#include <string_view>

namespace cyberpunk::editor {

struct BattlePreviewAsset {
    const char* id;
    const char* name;
    const char* category;
    const char* relativePath;
    const char* description;
    bool model = false;
};

std::span<const BattlePreviewAsset> battlePreviewAssets();

class BattleAssetPreview {
public:
    ~BattleAssetPreview();
    void configure(std::filesystem::path library, std::filesystem::path models);
    engine::editor::EditorProjectAsset asset(std::size_t index) const noexcept;
    bool select(std::string_view id, std::string* error);
    engine::editor::EditorProjectAssetPreviewInfo info() const noexcept;
    engine::editor::EditorProjectAssetAnimation animation(std::size_t index) const noexcept;
    void setOptions(const engine::editor::EditorProjectAssetPreviewOptions& options);
    void update(float seconds);
    void render(const engine::editor::EditorProjectRenderContext& context);

private:
    void releaseScope();
    float duration() const noexcept;
    void frameAsset();
    std::filesystem::path libraryRoot_, modelRoot_;
    std::vector<std::string> assetPaths_;
    const BattlePreviewAsset* selected_ = nullptr;
    std::unique_ptr<vfx::portable::PortableEffect> effect_;
    std::shared_ptr<const engine::render::gltf::scene::GltfSceneAsset> model_;
    engine::render::gltf::scene::GltfScenePose pose_;
    ColosseumMaterialColors materialColors_;
    engine::editor::EditorProjectAssetPreviewOptions options_{};
    float seconds_ = 0.0f, radius_ = 1.5f, centerY_ = 0.0f;
    int clip_ = -1;
    glm::mat4 world_{1.0f};
    std::uint32_t activeElements_ = 0, bones_ = 0;
    IWorldResourceScope* scopeOwner_ = nullptr;
    engine::render::WorldResourceScopeId scope_ = 0;
};

} // namespace cyberpunk::editor
