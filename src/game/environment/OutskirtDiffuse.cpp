#include "game/environment/OutskirtDiffuse.h"
#include "game/environment/OutdoorProfile.h"
#include "engine/core/Environment.h"
#include "engine/render/IRenderBackend.h"
#include "engine/render/gltf/GltfSceneAsset.h"
#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <stdexcept>

namespace cyberpunk::environment {
using namespace engine::render;
void OutskirtDiffuseBinding::bind(const gltf::scene::GltfSceneAsset& asset,const OutdoorProfile* profile) {
    transport_.reset();lastSources_.clear();packet_={};
    if(!profile) return;
    std::vector<WorldRectLight> sources;
    for(const auto& fixture:profile->fixtures) if(fixture.rectangle) sources.push_back(*fixture.rectangle);
    if(sources.empty()) return;
    const auto path=std::filesystem::path(asset.sourcePath).parent_path()/"diffuse-probes.json";
    if(!std::filesystem::exists(path)) throw std::runtime_error("Missing station diffuse transport; run Prepare-Outskirt-Bounce.ps1");
    if(std::filesystem::file_size(path)>2u*1024u*1024u) throw std::runtime_error("Diffuse transport exceeds cache size limit");
    std::ifstream input(path);nlohmann::json json;input>>json;
    auto transport=diffuseProbeTransportFromJson(json);
    if(transport.sceneIdentity!=diffuseSceneIdentity(asset))
        throw std::runtime_error("Station diffuse transport is stale; run Prepare-Outskirt-Bounce.ps1");
    // Validates source geometry while allowing fixture color, intensity and condition edits.
    relightDiffuseProbes(transport,sources);
    transport_=std::move(transport);
}
void OutskirtDiffuseBinding::apply(IRenderBackend& renderer,const WorldEnvironmentLighting& environment) {
    auto* probes=dynamic_cast<IWorldDiffuseProbes*>(&renderer);
    if(!probes) throw std::runtime_error("Diffuse probe renderer required");
    bool active=false;
    if(transport_&&environment.enabled&&!engine::env::flagEnabled("PHLOSION_DISABLE_DIFFUSE_BOUNCE"))
        for(std::size_t i=0;i<transport_->sources.size();++i)
            for(float c:environment.rectLights[i].radiance) active|=c>0;
    if(!active) {packet_={};lastSources_.clear();probes->setWorldDiffuseProbes(packet_);return;}
    const auto sources=std::span(environment.rectLights).first(transport_->sources.size());
    bool changed=lastSources_.size()!=sources.size();
    for(std::size_t i=0;!changed&&i<sources.size();++i) {
        const auto& a=sources[i];const auto& b=lastSources_[i];
        changed=a.position!=b.position||a.range!=b.range||a.halfU!=b.halfU||a.halfV!=b.halfV||a.radiance!=b.radiance||a.affectsDiffuseProbes!=b.affectsDiffuseProbes||a.channels!=b.channels;
    }
    if(changed) {packet_=relightDiffuseProbes(*transport_,sources);lastSources_.assign(sources.begin(),sources.end());}
    probes->setWorldDiffuseProbes(packet_);
}
nlohmann::json OutskirtDiffuseBinding::state() const {
    return {{"enabled",packet_[0][3]>0},{"probes",transport_?transport_->validity.size():0},
        {"sources",transport_?transport_->sources.size():0},{"scene_identity",transport_?transport_->sceneIdentity:""},
        {"method","static-single-bounce-sh9"}};
}
}
