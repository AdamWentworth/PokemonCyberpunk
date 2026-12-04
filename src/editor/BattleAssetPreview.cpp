#include "editor/BattleAssetPreview.h"
#include "engine/vfx/portable/PortableAudio.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <nlohmann/json.hpp>

namespace cyberpunk::editor {
namespace {
using namespace engine::editor;
using namespace engine::render::gltf::scene;

std::shared_ptr<const engine::audio::AudioClip> mixPreviewTrack(const vfxlibrary::Effect& effect) {
    using namespace engine::audio;
    constexpr auto framesPerMillisecond = sampleRate / 1000u;
    const auto frames = static_cast<std::size_t>(effect.durationMs) * framesPerMillisecond;
    if (frames == 0 || frames > 8u * 1024u * 1024u)
        throw std::runtime_error("The effect audio timeline exceeds the preview size limit.");
    std::vector<float> stereo(frames * 2u);
    for (const auto& cue : vfx::portable::loadAudio(effect)) {
        const auto offset = static_cast<std::size_t>(std::max(0, cue.startMs)) * framesPerMillisecond;
        if (!cue.clip || offset >= frames) continue;
        const auto source = cue.clip->samples();
        const auto channels = cue.clip->channels();
        const auto count = std::min(frames - offset, cue.clip->frameCount());
        for (std::size_t i = 0; i < count; ++i) {
            stereo[(offset + i) * 2u] += source[i * channels];
            stereo[(offset + i) * 2u + 1u] += source[i * channels + channels - 1u];
        }
    }
    for (auto& sample : stereo) sample = std::clamp(sample, -1.0f, 1.0f);
    std::shared_ptr<const AudioClip> track;
    std::string error;
    if (!AudioClip::create(sampleRate, 2, stereo, track, &error)) throw std::runtime_error(error);
    return track;
}

constexpr BattlePreviewAsset catalog[] = {
    {"vfx/bite-attack", "Bite - Attack", "Battle VFX/Bite", "bite/attack.vfx.json", "Bite jaws"},
    {"vfx/bite-damage", "Bite - Damage", "Battle VFX/Bite", "bite/damage.vfx.json", "Bite impact"},
    {"vfx/confusion-attack", "Confusion - Attack", "Battle VFX/Confusion", "confusion/attack-3d.vfx.json", "Confusion attack"},
    {"vfx/confusion-damage", "Confusion - Damage", "Battle VFX/Confusion", "confusion/damage.vfx.json", "Confusion impact"},
    {"vfx/moonlight", "Moonlight", "Battle VFX/Moonlight", "moonlight/special.vfx.json", "Moonlight healing effect"},
    {"vfx/morning-sun", "Morning Sun", "Battle VFX/Morning Sun", "morning-sun/special.vfx.json", "Morning Sun healing effect"},
    {"vfx/reflect", "Reflect", "Battle VFX/Reflect", "reflect/special.vfx.json", "Reflect barrier"},
    {"vfx/helping-hand-attack", "Helping Hand - Attack", "Battle VFX/Helping Hand", "helping-hand/attack.vfx.json", "Helping Hand attack phase"},
    {"vfx/helping-hand-special", "Helping Hand - Support", "Battle VFX/Helping Hand", "helping-hand/special.vfx.json", "Helping Hand support phase"},
    {"vfx/quick-attack-damage", "Quick Attack - Impact", "Battle VFX/Quick Attack", "quick-attack/damage.vfx.json", "Impact particles; the Pokemon's motion trail appears during battle"},
    {"vfx/swift-attack", "Swift - Attack", "Battle VFX/Swift", "swift/attack.vfx.json", "Swift stars"},
    {"vfx/swift-damage", "Swift - Damage", "Battle VFX/Swift", "swift/damage.vfx.json", "Swift impact"},
    {"vfx/swift-combined", "Swift - Combined", "Battle VFX/Swift", "swift/combined.vfx.json", "Swift attack and impact sequence"},
    {"vfx/tackle-damage", "Tackle - Impact", "Battle VFX/Tackle", "tackle/damage.vfx.json", "Tackle impact and smoke"},
    {"vfx/growl-attack", "Growl - Attack", "Battle VFX/Growl", "growl/attack.vfx.json", "Growl waves, rays and sound"},
    {"vfx/tail-whip-attack", "Tail Whip - Attack", "Battle VFX/Tail Whip", "tail-whip/attack.vfx.json", "Tail Whip ribbons and sound"},
    {"colosseum/umbreon", "Umbreon (Colosseum)", "Models/Colosseum/Pokemon", "umbreon/output/umbreon_engine.glb", "Original Colosseum model and animations", true},
    {"colosseum/espeon", "Espeon (Colosseum)", "Models/Colosseum/Pokemon", "espeon/output/espeon_engine.glb", "Original Colosseum model and animations", true},
    {"colosseum/poochyena", "Poochyena (Colosseum)", "Models/Colosseum/Pokemon", "poochyena/output/poochyena_engine.glb", "Original Colosseum model and animations", true},
    {"colosseum/zigzagoon", "Zigzagoon (Colosseum)", "Models/Colosseum/Pokemon", "zigzagoon/output/zigzagoon_engine.glb", "Original Colosseum model and animations", true},
    {"colosseum/umbreon-shiny", "Umbreon (Colosseum, Shiny)", "Models/Colosseum/Shiny Pokemon", "umbreon/output/umbreon_shiny_engine.glb", "Original shiny color parameters, model and animations", true},
    {"colosseum/espeon-shiny", "Espeon (Colosseum, Shiny)", "Models/Colosseum/Shiny Pokemon", "espeon/output/espeon_shiny_engine.glb", "Original shiny color parameters, model and animations", true},
    {"colosseum/poochyena-shiny", "Poochyena (Colosseum, Shiny)", "Models/Colosseum/Shiny Pokemon", "poochyena/output/poochyena_shiny_engine.glb", "Original shiny color parameters, model and animations", true},
    {"colosseum/zigzagoon-shiny", "Zigzagoon (Colosseum, Shiny)", "Models/Colosseum/Shiny Pokemon", "zigzagoon/output/zigzagoon_shiny_engine.glb", "Original shiny color parameters, model and animations", true},
    {"colosseum/wes", "Wes (Colosseum)", "Models/Colosseum/Trainers", "wes/output/wes_engine.glb", "Original Colosseum trainer and animations", true},
    {"colosseum/willie", "Rider Willie (Colosseum)", "Models/Colosseum/Trainers", "willie/output/willie_engine.glb", "Original Colosseum trainer and animations", true},
};

void require(bool ok, const std::string& error) {
    if (!ok) throw std::runtime_error(error);
}

struct MaterialChannel {
    const char* label;
    const GltfSceneTexture GltfSceneMaterial::*map;
    const bool GltfSceneMaterial::*available;
};

constexpr MaterialChannel channels[]{
    {"Base color", &GltfSceneMaterial::baseColor, &GltfSceneMaterial::hasBaseColorMap},
    {"Normal", &GltfSceneMaterial::normal, &GltfSceneMaterial::hasNormalMap},
    {"Metallic / roughness", &GltfSceneMaterial::metallicRoughness, &GltfSceneMaterial::hasMetallicRoughnessMap},
    {"Occlusion", &GltfSceneMaterial::occlusion, &GltfSceneMaterial::hasOcclusionMap},
    {"Emissive", &GltfSceneMaterial::emissive, &GltfSceneMaterial::hasEmissiveMap}
};

std::string materialName(const GltfSceneMaterial& material, int index) {
    return material.name.empty() ? "Material " + std::to_string(index + 1) : material.name;
}

std::string stationMaterialId(int index) {
    return "station/material/" + std::to_string(index);
}

std::string stationTextureId(const GltfSceneTexture& texture, std::string_view imageKey) {
    return "station/texture/" + (texture.contentHash
        ? std::to_string(texture.contentHash) + (texture.textureSrgb ? "-srgb" : "-linear")
        : std::string(imageKey));
}

std::string dimensions(const GltfSceneTexture& texture) {
    return std::to_string(texture.width) + " × " + std::to_string(texture.height);
}
}

std::vector<StationSurfaceAsset> stationSurfaceAssets(const GltfSceneAsset& asset,
    const StationSurfaceUses& materialUses) {
    std::vector<StationSurfaceAsset> entries;
    std::map<std::string, std::size_t> textures;
    constexpr auto sharedFolder = "Environment/Surfaces";
    for (const auto& [index, users] : materialUses) {
        const auto& material = asset.materials.at(static_cast<std::size_t>(index));
        StationSurfaceAsset entry{stationMaterialId(index), materialName(material, index),
            "Roughness  " + std::to_string(material.roughnessFactor) +
            "\nMetallic  " + std::to_string(material.metallicFactor), {}, {}, false};
        std::string useList;
        for (const auto& [user, folder] : users) {
            if (entry.folder.empty()) entry.folder = folder;
            if (entry.folder != folder) entry.folder = sharedFolder;
            if (!useList.empty()) useList += ", ";
            useList += user;
        }
        for (std::size_t slot = 0; slot < std::size(channels); ++slot) {
            const auto& channel = channels[slot];
            const auto& texture = material.*(channel.map);
            if (!(material.*(channel.available)) || texture.empty()) continue;
            const auto key = std::to_string(index) + "/" + std::to_string(slot);
            const auto id = stationTextureId(texture, key);
            const auto binding = entry.name + " · " + channel.label;
            const auto size = dimensions(texture);
            const auto [match, inserted] = textures.emplace(id, entries.size());
            const auto use = binding + " (" + useList + ")";
            if (inserted) {
                entries.push_back({id, binding, size + "\n" + use, key, entry.folder, true});
            } else {
                entries[match->second].detail += "\n" + use;
                if (entries[match->second].folder != entry.folder) entries[match->second].folder = sharedFolder;
            }
            entry.detail += "\n" + std::string(channel.label) + "  " + size;
            if (slot == 0) entry.imageKey = key;
        }
        entry.detail += "\nUsed by  " + useList;
        entries.push_back(std::move(entry));
    }
    return entries;
}

std::string describeModelParts(const GltfSceneAsset& asset, std::span<const int> excludedNodes, bool linkStationSurfaces) {
    using nlohmann::json;
    struct Mesh { std::size_t vertices=0, triangles=0, sections=0; bool skinned=false; };
    std::map<int,Mesh> meshes;
    std::set<int> skins, materials;
    for(const auto& primitive:asset.primitives) {
        if(std::ranges::binary_search(excludedNodes,primitive.nodeIndex)) continue;
        auto& mesh=meshes[primitive.nodeIndex];
        ++mesh.sections;
        mesh.vertices+=primitive.vertices.size();
        mesh.triangles+=primitive.indices.size()/3;
        mesh.skinned|=primitive.skinIndex>=0;
        if(primitive.skinIndex>=0) skins.insert(primitive.skinIndex);
        if(primitive.materialIndex>=0) materials.insert(primitive.materialIndex);
    }
    auto rows=json::array();
    for(const auto& [index,mesh]:meshes) {
        const auto& node=asset.nodes.at(static_cast<std::size_t>(index));
        const auto name=node.name.empty()?"Mesh "+std::to_string(node.meshIndex+1):node.name;
        rows.push_back({{"name",name},{"type",mesh.skinned?"Skeletal Mesh":"Static Mesh"},
            {"detail",std::to_string(mesh.vertices)+" vertices · "+std::to_string(mesh.triangles)+" triangles · "+
                std::to_string(mesh.sections)+" sections"}});
    }
    for(const int index:skins) {
        const auto& skin=asset.skins.at(static_cast<std::size_t>(index));
        auto joints=std::to_string(skin.joints.size())+" joints";
        for(const int node:skin.joints) {
            const auto& name=asset.nodes.at(static_cast<std::size_t>(node)).name;
            if(!name.empty()) joints+="\n"+name;
        }
        rows.push_back({{"name","Skeleton "+std::to_string(index+1)},{"type","Skeleton"},{"detail",std::move(joints)}});
    }
    // Shared embedded images get a single row with all of their material uses.
    auto textures=json::array();
    std::map<std::string,std::size_t> sharedTextures;
    for(const int index:materials) {
        const auto& material=asset.materials.at(static_cast<std::size_t>(index));
        const auto name=materialName(material,index);
        auto row=json{{"name",name},{"type","Material"}};
        if(linkStationSurfaces) row["asset_id"]=stationMaterialId(index);
        auto detail="Roughness  "+std::to_string(material.roughnessFactor)+"\nMetallic  "+std::to_string(material.metallicFactor);
        for(std::size_t slot=0;slot<std::size(channels);++slot) {
            const auto& channel=channels[slot];
            const auto& texture=material.*(channel.map);
            if(!(material.*(channel.available))||texture.empty()) continue;
            const auto key=std::to_string(index)+"/"+std::to_string(slot);
            const auto identity=linkStationSurfaces?stationTextureId(texture,key):texture.cacheKey.empty()?key:texture.cacheKey;
            const auto [entry,inserted]=sharedTextures.emplace(identity,textures.size());
            const auto binding=name+" · "+channel.label;
            const auto size=dimensions(texture);
            if(inserted) {
                textures.push_back({{"name",binding},{"type","Texture"},{"image_key",key},{"detail",size+"\n"+binding}});
                if(linkStationSurfaces) textures.back()["asset_id"]=identity;
            } else {
                auto& previous=textures.at(entry->second).at("detail").get_ref<std::string&>();
                previous+="\n"+binding;
            }
            detail+="\n"+std::string(channel.label)+"  "+size;
            if(slot==0) row["image_key"]=key;
        }
        row["detail"]=std::move(detail);
        rows.push_back(std::move(row));
    }
    for(auto& texture:textures) rows.push_back(std::move(texture));
    if(!skins.empty()||excludedNodes.empty()) {
        for(const auto& clip:asset.animations) {
            rows.push_back({{"name",clip.name},{"type","Animation"},{"detail",std::to_string(clip.durationSec)+" seconds"}});
        }
    }
    return rows.dump();
}

EditorAssetPartImage modelPartImage(const GltfSceneAsset& asset, std::string_view key) {
    const auto divider=key.find('/');
    if(divider==std::string_view::npos) return {};
    std::size_t materialIndex=0, channelIndex=0;
    const auto first=std::from_chars(key.data(),key.data()+divider,materialIndex);
    const auto second=std::from_chars(key.data()+divider+1,key.data()+key.size(),channelIndex);
    if(first.ec!=std::errc{}||second.ec!=std::errc{}||first.ptr!=key.data()+divider||second.ptr!=key.data()+key.size()||
        materialIndex>=asset.materials.size()||channelIndex>=std::size(channels)) return {};
    const auto& material=asset.materials[materialIndex];
    const auto& channel=channels[channelIndex];
    const auto& texture=material.*(channel.map);
    if(!(material.*(channel.available))||texture.empty()) return {};
    return {texture.rgba.data(),texture.width,texture.height};
}

std::span<const BattlePreviewAsset> battlePreviewAssets() { return catalog; }
BattleAssetPreview::~BattleAssetPreview() { releaseScope(); }
const GltfSceneAsset* BattleAssetPreview::inspectedModel(std::string_view id) const noexcept {
    return selected_&&id==selected_->id?model_.get():nullptr;
}
void BattleAssetPreview::releaseScope() {
    if (scopeOwner_ && scope_) scopeOwner_->requestWorldResourceScopeRelease(scope_);
    scopeOwner_ = nullptr;
    scope_ = 0;
}
void BattleAssetPreview::configure(std::filesystem::path library, std::filesystem::path models) {
    libraryRoot_ = std::move(library);
    modelRoot_ = std::move(models);
    assetPaths_.clear();
    for (const auto& item : catalog) {
        std::string path = item.model ? std::string(item.id).substr(10) : item.relativePath;
        if (!item.model) path.resize(path.size() - std::string_view(".vfx.json").size());
        assetPaths_.push_back((item.model ? "colosseum://" : "vfxlibrary://") + path);
    }
}
EditorProjectAsset BattleAssetPreview::asset(std::size_t index) const noexcept {
    if (index >= std::size(catalog)) return {};
    const auto& item = catalog[index];
    // Resolve catalog entries against configured roots, never arbitrary input.
    return {item.id, item.name, item.model ? "Animated Model" : "Visual Effect",
        item.category, index < assetPaths_.size() ? assetPaths_[index].c_str() : item.id,
        item.description, true, false};
}
void BattleAssetPreview::resetSelection() {
    releaseScope();
    sound(EditorAssetPreviewSoundAction::Disable);
    audioTrack_.reset();
    soundOnly_ = false;
    selected_.reset();
    effect_.reset();
    model_.reset();
    pose_ = {};
    excludedNodes_.clear();
    materialColors_ = {};
    preparedScene_ = false;
    options_ = {};
    seconds_ = 0;
    activeElements_ = bones_ = 0;
    clip_ = -1;
}

bool BattleAssetPreview::selectSound(const char* id, const char* description, const std::filesystem::path& path,
                                     std::string* error) {
    resetSelection();
    try {
        audioTrack_ = vfx::portable::loadPcmWav(path);
        require(bool(audioTrack_), "The sound file is unavailable.");
        soundOnly_ = true;
        selected_ = Selection{id, description};
        options_.animationPlaying = false;
        if (error) error->clear();
        return true;
    } catch (const std::exception& exception) {
        if (error) *error = exception.what();
        return false;
    }
}

bool BattleAssetPreview::selectScene(const BattlePreviewAsset& entry, std::shared_ptr<const GltfSceneAsset> asset,
                                   std::span<const int> excludedNodes, std::string* error,
                                   std::optional<ScenePreviewBounds> bounds, int startClip) {
    resetSelection();
    try {
        require(bool(asset), "The prepared scene is unavailable.");
        require(startClip >= kBindPoseClip && startClip < static_cast<int>(asset->animations.size()),
            "The prepared asset is missing its authored animation.");
        selected_ = Selection{entry.id, entry.description};
        model_ = std::move(asset);
        excludedNodes_.assign(excludedNodes.begin(), excludedNodes.end());
        std::ranges::sort(excludedNodes_);
        preparedScene_ = true;
        clip_ = startClip;
        std::set<int> joints;
        for (const auto& skin : model_->skins) joints.insert(skin.joints.begin(), skin.joints.end());
        bones_ = static_cast<std::uint32_t>(joints.size());
        frameAsset(bounds);
        if (error) error->clear();
        return true;
    } catch (const std::exception& e) {
        resetSelection();
        if (error) *error = e.what();
        return false;
    }
}

bool BattleAssetPreview::selectSceneFile(const BattlePreviewAsset& entry, const std::string& path,
                                       int startClip, std::string* error) {
    std::shared_ptr<const GltfSceneAsset> model;
    if (!loadGltfSceneAsset(path, model, error)) {
        resetSelection();
        return false;
    }
    return selectScene(entry, std::move(model), {}, error, {}, startClip);
}

bool BattleAssetPreview::select(std::string_view id, std::string* error) {
    resetSelection();
    try {
        const auto found = std::find_if(std::begin(catalog), std::end(catalog),
            [&](const auto& item) { return id == item.id; });
        require(found != std::end(catalog), "Unknown battle preview asset: " + std::string(id));
        const auto& root = found->model ? modelRoot_ : libraryRoot_;
        require(!root.empty(), found->model
            ? "Colosseum model directory is not configured. Open the project with Launch-Editor.ps1."
            : "VFXLibrary is not configured. Open the project with Launch-Editor.ps1.");
        const auto path = root / (found->model ? "" : "effects/colosseum") / found->relativePath;
        require(std::filesystem::is_regular_file(path), "Preview asset is missing: " + path.string());
        if (found->model) {
            std::string problem;
            require(loadGltfSceneAsset(path.string(), model_, &problem), problem);
            auto colorsPath = path;
            colorsPath.replace_extension(".materials.json");
            materialColors_.load(colorsPath, *model_);
            if (!model_->animations.empty()) clip_ = 0;
            for (std::size_t i = 0; i < model_->animations.size(); ++i) {
                const auto& name = model_->animations[i].name;
                if (name.find("Idle") != std::string::npos || name == "ken_a1_01_Anim") {
                    clip_ = static_cast<int>(i);
                    break;
                }
            }
            std::set<int> joints;
            for (const auto& skin : model_->skins) joints.insert(skin.joints.begin(), skin.joints.end());
            bones_ = static_cast<std::uint32_t>(joints.size());
        } else {
            effect_ = std::make_unique<vfx::portable::PortableEffect>(path);
            require(effect_->effect().durationMs > 0, "Preview effect has no duration.");
            clip_ = 0;
        }
        selected_ = Selection{found->id, found->description};
        frameAsset();
        if (error) error->clear();
        return true;
    } catch (const std::exception& e) {
        selected_.reset();
        effect_.reset();
        model_.reset();
        if (error) *error = e.what();
        return false;
    }
}

void BattleAssetPreview::frameAsset(std::optional<ScenePreviewBounds> bounds) {
    radius_ = 1.5f;
    centerY_ = 0;
    world_ = glm::mat4(1);
    // Retain the established inspector framing for existing Bite/Confusion assets.
    if (std::string_view(selected_->id).starts_with("vfx/bite-") ||
        std::string_view(selected_->id).starts_with("vfx/confusion-")) {
        if (std::string_view(selected_->id) == "vfx/confusion-damage") radius_ = .5f;
        return;
    }
    glm::vec3 lo(std::numeric_limits<float>::max()), hi(-std::numeric_limits<float>::max());
    const auto include = [&](glm::vec3 point) { lo = glm::min(lo, point); hi = glm::max(hi, point); };
    if (model_) {
        GltfScenePose pose;
        std::string error;
        require(sampleGltfScenePose(model_, 0, clip_, pose, &error), error);
        vertices_ = triangles_ = materials_ = textures_ = 0;
        std::set<int> usedMaterials;
        for (std::size_t p = 0; p < model_->primitives.size(); ++p) {
            const auto& primitive = model_->primitives[p];
            if (std::ranges::binary_search(excludedNodes_, primitive.nodeIndex)) continue;
            vertices_ += static_cast<std::uint32_t>(primitive.vertices.size());
            triangles_ += static_cast<std::uint32_t>(primitive.triangleCount);
            if (primitive.materialIndex >= 0) usedMaterials.insert(primitive.materialIndex);
            if (bounds) continue;
            for (const auto& v : primitive.vertices) {
                glm::vec4 position(v.x, v.y, v.z, 1);
                if (!pose.palettes[p].empty()) {
                    const std::array<float, 4> weights{v.weight0, v.weight1, v.weight2, v.weight3};
                    const std::array<float, 4> joints{v.joint0, v.joint1, v.joint2, v.joint3};
                    glm::vec4 skinned(0);
                    for (std::size_t j = 0; j < 4; ++j) if (weights[j] > 0)
                        skinned += weights[j] * pose.palettes[p].at(static_cast<std::size_t>(joints[j])) * position;
                    position = skinned;
                }
                include(glm::vec3(pose.global.at(primitive.nodeIndex) * position));
            }
        }
        materials_ = static_cast<std::uint32_t>(usedMaterials.size());
        for (auto index : usedMaterials) {
            const auto& material = model_->materials[index];
            textures_ += material.hasBaseColorMap + material.hasNormalMap + material.hasMetallicRoughnessMap
                + material.hasOcclusionMap + material.hasEmissiveMap;
        }
    } else {
        for (int step = 1; step <= 8; ++step) {
            const auto draws = effect_->sample(effect_->effect().durationMs * step / 10,
                glm::mat4(1), glm::vec3(1,0,0), glm::vec3(0,1,0));
            for (const auto& draw : draws) for (const auto& v : draw.vertices) include({v.x,v.y,v.z});
        }
    }
    if (!bounds && lo.x > hi.x) return;
    const glm::vec3 center = bounds ? bounds->center : (lo + hi) * .5f;
    const float extent = bounds ? bounds->radius : std::max(.1f, glm::length(hi - lo) * .5f);
    const float scale = std::min(1.0f, 4.0f / extent);
    radius_ = std::max(.45f, extent * scale);
    centerY_ = center.y * scale;
    world_ = glm::scale(glm::mat4(1), glm::vec3(scale)) *
        glm::translate(glm::mat4(1), glm::vec3(-center.x,0,-center.z));
}

float BattleAssetPreview::duration() const noexcept {
    if (soundOnly_) return static_cast<float>(audioTrack_->frameCount()) / engine::audio::sampleRate;
    if (effect_) return effect_->effect().durationMs / 1000.0f;
    if (model_ && clip_ >= 0) return model_->animations[clip_].durationSec;
    return 0;
}
EditorProjectAssetPreviewInfo BattleAssetPreview::info() const noexcept {
    if (!selected_) return {};
    EditorProjectAssetPreviewInfo result;
    result.kind = soundOnly_ ? EditorProjectAssetPreviewKind::Sound
        : model_ ? EditorProjectAssetPreviewKind::AnimatedScene : EditorProjectAssetPreviewKind::VisualEffect;
    result.assetId = selected_->id;
    result.status = model_ && !preparedScene_ ? "Recovered Colosseum model and animations. Some source materials are approximate."
                                              : selected_->description;
    if (model_) {
        result.vertexCount = preparedScene_ ? vertices_ : static_cast<std::uint32_t>(model_->stats.vertexCount);
        result.triangleCount = preparedScene_ ? triangles_ : static_cast<std::uint32_t>(model_->stats.indexCount / 3);
        result.materialCount = preparedScene_ ? materials_ : static_cast<std::uint32_t>(model_->stats.materialCount);
        result.textureCount = preparedScene_ ? textures_ : static_cast<std::uint32_t>(model_->stats.textureCount);
        result.boneCount = bones_;
    }
    result.activeElementCount = activeElements_;
    result.animationCount = model_ ? model_->animations.size() : effect_ ? 1 : 0;
    result.animationIndex = clip_;
    result.animationTimeSeconds = seconds_;
    result.animationDurationSeconds = duration();
    result.boundsRadius = radius_;
    result.boundsCenterY = centerY_;
    result.ready = true;
    return result;
}
EditorProjectAssetAnimation BattleAssetPreview::animation(std::size_t index) const noexcept {
    if (model_ && index < model_->animations.size()) {
        const auto& clip = model_->animations[index];
        return {clip.name.c_str(), clip.durationSec};
    }
    if (effect_ && index == 0) return {"Effect loop", duration()};
    return {};
}
void BattleAssetPreview::setOptions(const EditorProjectAssetPreviewOptions& options) {
    if (model_ && options.animationIndex >= -1 &&
        options.animationIndex < static_cast<int>(model_->animations.size()) && clip_ != options.animationIndex) {
        clip_ = options.animationIndex;
        seconds_ = 0;
    }
    if (soundOnly_ && options.animationPlaying && !options_.animationPlaying &&
        !options.seekRequested && seconds_ >= duration()) seconds_ = 0.0f;
    if (options.seekRequested || options.animationPlaying != options_.animationPlaying ||
        options.playbackSpeed != options_.playbackSpeed) stopSound();
    options_ = options;
    if (options.seekRequested && std::isfinite(options.seekTimeSeconds))
        seconds_ = std::clamp(options.seekTimeSeconds, 0.0f, duration());
}

void BattleAssetPreview::stopSound() {
    audioOutput_.stopAll();
    soundStarted_ = false;
    soundPeak_ = 0.0f;
    soundRemainder_ = 0.0;
}

EditorAssetPreviewSoundInfo BattleAssetPreview::sound(EditorAssetPreviewSoundAction action) {
    const auto cues = soundOnly_ ? 1u : effect_ ? static_cast<std::uint32_t>(effect_->effect().audio.size()) : 0u;
    if (action == EditorAssetPreviewSoundAction::Disable) {
        stopSound();
        audioOutput_.shutdown();
        soundEnabled_ = false;
        soundStatus_.clear();
    } else if (action == EditorAssetPreviewSoundAction::Enable && cues && !soundEnabled_) {
        soundStatus_.clear();
        try {
            if (!audioTrack_) audioTrack_ = mixPreviewTrack(effect_->effect());
            soundEnabled_ = true;
            audioOutput_.start(&soundStatus_);
        } catch (const std::exception& error) {
            soundStatus_ = error.what();
        }
    }
    return {cues, soundEnabled_, audioOutput_.deviceReady(), soundPeak_,
        soundStatus_.empty() ? nullptr : soundStatus_.c_str()};
}

void BattleAssetPreview::updateSound(float seconds) {
    if (!soundEnabled_ || !audioTrack_ || seconds <= 0.0f ||
        options_.playbackSpeed < .1f || options_.playbackSpeed > 3.0f) return;
    using namespace engine::audio;
    if (!soundStarted_) {
        const auto frame = static_cast<double>(seconds_) * sampleRate;
        const auto limit = static_cast<double>(audioTrack_->frameCount());
        if (soundOnly_ && frame >= limit) return;
        AudioVoiceId voice;
        std::string diagnostic;
        soundStarted_ = audioMixer_.play(audioTrack_, {.gain = .65f, .loop = !soundOnly_,
            .startFrame = std::fmod(frame, limit), .playbackRate = options_.playbackSpeed}, voice, &diagnostic);
        if (!soundStarted_) {
            soundStatus_ = std::move(diagnostic);
            return;
        }
    }
    const auto frames = static_cast<double>(std::min(seconds, .1f)) * sampleRate + soundRemainder_;
    auto remaining = static_cast<std::size_t>(frames);
    soundRemainder_ = frames - static_cast<double>(remaining);
    while (remaining > 0) {
        const auto block = std::min<std::size_t>(4096u, remaining);
        std::string diagnostic;
        if (!audioOutput_.pump(block, &diagnostic)) {
            soundStatus_ = std::move(diagnostic);
            audioOutput_.shutdown();
            return;
        }
        soundPeak_ = std::max(soundPeak_, audioOutput_.lastPeak());
        remaining -= block;
    }
}

void BattleAssetPreview::update(float seconds) {
    if (selected_ && options_.animationPlaying && duration() > 0 && std::isfinite(seconds) &&
        std::isfinite(options_.playbackSpeed)) {
        updateSound(seconds);
        const auto next = seconds_ + std::max(0.0f, seconds) * std::max(0.0f, options_.playbackSpeed);
        seconds_ = soundOnly_ ? std::min(next, duration()) : std::fmod(next, duration());
        if (soundOnly_ && seconds_ >= duration()) options_.animationPlaying = false;
    }
}
void BattleAssetPreview::render(const EditorProjectRenderContext& context) {
    if (!selected_ || soundOnly_ || !context.renderer || !context.viewProjectionMatrix4x4) return;
    if (!scopeOwner_) {
        scopeOwner_ = dynamic_cast<IWorldResourceScope*>(context.renderer);
        require(scopeOwner_ != nullptr, "Preview renderer has no resource-scope support.");
        constexpr std::uint64_t stationBudget = 1024ull * 1024ull * 1024ull;
        scope_ = scopeOwner_->createWorldResourceScope(preparedScene_ ? stationBudget : 256u * 1024u * 1024u);
        require(scope_ != 0, "Could not allocate preview resource scope.");
        if (preparedScene_ && model_->generation)
            require(scopeOwner_->bindWorldResourceAssetGroup(scope_, model_->generation, stationBudget),
                "Could not attach the prepared station to the preview resource scope.");
    }
    if (model_) {
        if (!options_.showMesh) return;
        std::string error;
        const float sampleTime = duration() > 0 ? std::min(seconds_, std::nextafter(duration(), 0.0f)) : 0;
        // Deferred backends retain borrowed skin palettes until endFrame.
        require(sampleGltfScenePose(model_, sampleTime, clip_, pose_, &error), error);
        GltfSceneDrawOptions draw;
        std::copy_n(context.viewProjectionMatrix4x4, 16, draw.viewProjectionMatrix.begin());
        std::copy_n(glm::value_ptr(world_), 16, draw.instanceTransform.begin());
        if (context.cameraWorldPosition3) std::copy_n(context.cameraWorldPosition3, 3, draw.cameraPosition.begin());
        if (context.cameraForward3) std::copy_n(context.cameraForward3, 3, draw.cameraForward.begin());
        if (context.cameraTarget3) std::copy_n(context.cameraTarget3, 3, draw.cameraTarget.begin());
        draw.surfaceWidth = context.surfaceWidth;
        draw.surfaceHeight = context.surfaceHeight;
        draw.resourceScope = scope_;
        draw.excludedNodes = excludedNodes_;
        draw.baseColorFactors = materialColors_.sample(clip_, sampleTime);
        GltfSceneDrawStats stats;
        require(drawGltfSceneAsset(*context.renderer, *model_, pose_, draw, stats, &error), error);
    } else {
        const glm::vec3 forward = context.cameraForward3 ? glm::make_vec3(context.cameraForward3) : glm::vec3(0,0,-1);
        const glm::vec3 right = glm::normalize(glm::cross(forward, glm::vec3(0,1,0)));
        const glm::vec3 up = glm::normalize(glm::cross(right, forward));
        const auto time = static_cast<std::int64_t>(seconds_ * 1000);
        activeElements_ = static_cast<std::uint32_t>(effect_->sample(time, world_, right, up).size());
        require(scopeOwner_->beginWorldResourceScope(scope_), "Could not activate preview resource scope.");
        try {
            effect_->render(*context.renderer, time, world_, right, up, context.viewProjectionMatrix4x4,
                context.surfaceWidth, context.surfaceHeight);
        } catch (...) {
            scopeOwner_->endWorldResourceScope();
            throw;
        }
        require(scopeOwner_->endWorldResourceScope(), "Could not finish preview resource scope.");
    }
}
} // namespace cyberpunk::editor
