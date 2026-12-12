#pragma once

#include "engine/editor/EditorAssetParts.h"
#include "engine/editor/EditorProjectPlugin.h"
#include "engine/audio/SdlAudioOutput.h"
#include "engine/render/IWorldSurfaceBuffer.h"
#include "engine/render/gltf/GltfSceneRenderer.h"
#include "engine/render/gltf/GltfSceneLod.h"
#include "engine/vfx/portable/PortableEffect.h"
#include "editor/ColosseumMaterialColors.h"

#include <filesystem>
#include <map>
#include <optional>
#include <set>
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

struct ScenePreviewBounds {
    glm::vec3 center;
    float radius;
};

struct StationSurfaceAsset {
    std::string id, name, detail, imageKey, folder;
    bool texture = false;
};

using StationSurfaceUses = std::map<int, std::set<std::pair<std::string_view, std::string_view>>>;
std::vector<StationSurfaceAsset> stationSurfaceAssets(const engine::render::gltf::scene::GltfSceneAsset& asset,
    const StationSurfaceUses& materialUses);
std::string describeModelParts(const engine::render::gltf::scene::GltfSceneAsset& asset,
    std::span<const int> excludedNodes, bool linkStationSurfaces = false);
engine::editor::EditorAssetPartImage modelPartImage(const engine::render::gltf::scene::GltfSceneAsset& asset, std::string_view key);

class BattleAssetPreview {
public:
    ~BattleAssetPreview();
    void configure(std::filesystem::path library, std::filesystem::path models);
    engine::editor::EditorProjectAsset asset(std::size_t index) const noexcept;
    bool select(std::string_view id, std::string* error);
    bool selectSound(const char* id, const char* description, const std::filesystem::path&, std::string* error);
    bool selectScene(const BattlePreviewAsset& entry, std::shared_ptr<const engine::render::gltf::scene::GltfSceneAsset> asset,
        std::span<const int> excludedNodes, std::string* error, std::optional<ScenePreviewBounds> bounds = {},
        int startClip = engine::render::gltf::scene::kBindPoseClip);
    bool selectSceneFile(const BattlePreviewAsset& entry, const std::string& path, int startClip, std::string* error);
    engine::editor::EditorProjectAssetPreviewInfo info() const noexcept;
    engine::editor::EditorProjectAssetAnimation animation(std::size_t index) const noexcept;
    void setOptions(const engine::editor::EditorProjectAssetPreviewOptions& options);
    engine::editor::EditorAssetPreviewSoundInfo sound(engine::editor::EditorAssetPreviewSoundAction);
    void update(float seconds);
    void render(const engine::editor::EditorProjectRenderContext& context);
    const engine::render::gltf::scene::GltfSceneAsset* inspectedModel(std::string_view id) const noexcept;

private:
    void releaseScope();
    void resetSelection();
    std::uint32_t renderModelTemporal(engine::render::IWorldSurfaceBuffer&, IRenderBackend&,
        engine::render::gltf::scene::GltfSceneDrawOptions);
    void stopSound();
    void updateSound(float seconds);
    float duration() const noexcept;
    void frameAsset(std::optional<ScenePreviewBounds> bounds = {});
    std::filesystem::path libraryRoot_, modelRoot_;
    std::vector<std::string> assetPaths_;
    struct Selection { const char* id; const char* description; };
    std::optional<Selection> selected_;
    std::unique_ptr<vfx::portable::PortableEffect> effect_;
    std::shared_ptr<const engine::audio::AudioClip> audioTrack_;
    bool soundOnly_ = false;
    bool soundEnabled_ = false;
    bool soundStarted_ = false;
    float soundPeak_ = 0.0f;
    double soundRemainder_ = 0.0;
    std::string soundStatus_;
    engine::audio::AudioMixer audioMixer_;
    engine::audio::SdlAudioOutput audioOutput_{audioMixer_};
    std::shared_ptr<const engine::render::gltf::scene::GltfSceneAsset> model_;
    engine::render::gltf::scene::GltfScenePose pose_;
    std::vector<int> excludedNodes_;
    bool preparedScene_ = false;
    std::uint32_t vertices_ = 0, triangles_ = 0, materials_ = 0, textures_ = 0;
    ColosseumMaterialColors materialColors_;
    engine::editor::EditorProjectAssetPreviewOptions options_{};
    float seconds_ = 0.0f, radius_ = 1.5f, centerY_ = 0.0f;
    int clip_ = -1;
    glm::mat4 world_{1.0f};
    std::uint32_t activeElements_ = 0, bones_ = 0;
    std::optional<std::uint32_t> lodTriangles_;
    engine::render::gltf::scene::GltfSkinnedLodState lodState_;
    IWorldResourceScope* scopeOwner_ = nullptr;
    engine::render::WorldResourceScopeId scope_ = 0;
    engine::render::IWorldSurfaceBuffer* temporalSurface_ = nullptr;
    engine::render::WorldMotionHistory motionHistory_;
    std::uint64_t temporalFrame_ = 0;
    bool temporalReset_ = true;
    glm::vec3 previousCamera_{};
    glm::vec3 previousForward_{};
    float previewDelta_ = 0.0f;
};

} // namespace cyberpunk::editor
