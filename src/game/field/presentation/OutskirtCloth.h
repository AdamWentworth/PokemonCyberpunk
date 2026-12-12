#pragma once

#include "engine/collision/ClothPatch.h"
#include "engine/render/gltf/GltfSceneAsset.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <glm/vec2.hpp>
#include <nlohmann/json_fwd.hpp>

namespace cyberpunk::field::presentation {

class OutskirtCloth {
public:
    OutskirtCloth(const engine::render::gltf::scene::GltfSceneAsset&, const std::filesystem::path&);
    void apply(engine::render::gltf::scene::GltfScenePose&, const glm::mat4& placement,
               int tick, int resets, bool indoors, glm::vec2 wind);
    nlohmann::json state(bool includeOffsets) const;

private:
    struct Influence {
        std::uint32_t index;
        float weight;
    };
    struct Particle {
        glm::vec3 rest;
        std::vector<Influence> joints;
    };
    struct Collider {
        std::uint32_t joint;
        engine::collision::ClothCapsule bind;
    };
    struct MeshSample {
        glm::vec3 position;
        std::array<Influence, 4> joints;
    };
    struct Binding {
        std::string node, joint;
        std::size_t primitive, slot;
        std::uint32_t meshNode;
        std::vector<Influence> samples;
        std::vector<MeshSample> contactPoints;
        std::vector<Influence> neighbors;
        glm::vec3 delta{0.f};
    };
    struct SeamPair {
        std::vector<Influence> influences;
        float inverseWeightSquared = 0.f;
    };
    std::size_t guardSeams(glm::vec3 axis);

    std::vector<glm::mat4> bindInverse_, transforms_;
    std::vector<std::uint32_t> joints_;
    std::vector<Particle> particles_;
    std::vector<Collider> colliders_;
    std::vector<Binding> bindings_;
    std::vector<SeamPair> seams_;
    std::vector<glm::vec3> targets_, rawDisplacements_, displacements_, seamBase_;
    std::vector<std::array<glm::vec3, 12>> seamContacts_;
    std::vector<engine::collision::ClothCapsule> capsules_;
    std::unique_ptr<engine::collision::ClothPatch> patch_;
    float gravity_ = 0.f, strength_ = 1.f, windResponse_ = 0.f, turnLag_ = 0.f, transport_ = 0.f;
    float renderClearance_ = 0.f, surfaceSmoothing_ = 0.f, seamClearance_ = 0.f;
    std::size_t guarded_ = 0, guardedSeams_ = 0, seamContactsGuarded_ = 0;
    bool protectSeamContacts_ = false;
    std::size_t pinned_ = 0, linkCount_ = 0;
    int tick_ = -1, resets_ = -1, restarts_ = 0, transports_ = 0;
    bool indoors_ = false;
    glm::vec2 wind_{};
    glm::vec3 position_{}, forward_{0.f, 0.f, 1.f};
};

} // namespace cyberpunk::field::presentation
