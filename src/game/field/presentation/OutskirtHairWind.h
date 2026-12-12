#pragma once

#include "engine/collision/HairGuideChain.h"
#include "engine/render/gltf/GltfSceneAsset.h"

#include <array>
#include <filesystem>
#include <glm/gtc/quaternion.hpp>
#include <glm/vec2.hpp>
#include <nlohmann/json_fwd.hpp>
#include <vector>

namespace cyberpunk::field::presentation {

class OutskirtHairWind {
public:
    OutskirtHairWind(const engine::render::gltf::scene::GltfSceneAsset&,
                     const std::filesystem::path&);
    void apply(engine::render::gltf::scene::GltfScenePose&, const glm::mat4& placement,
               int tick, int resets, bool indoors, glm::vec2 air, double seconds);
    nlohmann::json state() const;

private:
    struct Control {
        std::string name;
        float displacementAt20, responseHz, flutterHz;
        glm::vec3 offset{0.f}, velocity{0.f};
    };
    struct Binding {
        std::size_t primitive, slot, control;
        int meshNode;
    };

    struct ContactProbe {
        glm::vec3 point, normal;
        float travel;
        glm::vec2 weights;
    };
    struct GarmentProbe {
        glm::vec3 point;
        float influence;
    };
    struct Feather {
        glm::vec3 root, tangent;
        float flexion, rate, flutterHz, phase;
        glm::vec3 bend{0.f}, velocity{0.f};
        int guide = -1;
        float length = 0.f;
        float contactScale = 1.f;
        std::vector<ContactProbe> contacts;
        std::vector<GarmentProbe> garmentProbes;
        float garmentLift = 0.f;
    };
    struct FeatherBank {
        std::array<std::size_t, 2> draws;
        int meshNode = -1;
        std::vector<Feather> feathers;
    };

    struct GarmentSphere {
        std::size_t draw;
        int node;
        glm::vec3 center;
        float radius;
        std::array<std::size_t,4> joints;
        std::array<float,4> weights;
    };
    struct Guide {
        std::string name;
        engine::collision::HairGuideChain chain;
        float windInfluence;
        glm::quat middleRotation{1.f, 0.f, 0.f, 0.f}, tipRotation{1.f, 0.f, 0.f, 0.f};
    };

    struct NeighborContact {
        std::size_t a, b, p, q;
        glm::vec3 restDirection;
        float distance;
    };
    void bindGuides(const nlohmann::json&);
    void bindNeighbors(const nlohmann::json&);
    void bindGarment(const engine::render::gltf::scene::GltfSceneAsset&, const nlohmann::json&);
    void separateGarment(engine::render::gltf::scene::GltfScenePose&, float dt, bool restart);
    void bindContactProbes(FeatherBank&, const nlohmann::json&);
    float contactScale(Feather&, const glm::mat4& tip, const glm::mat4& middle, float dt, bool restart);
    void updateGuides(glm::vec3 wind, glm::vec3 drag, glm::vec3 turn, float dt, bool restart, double seconds);
    void bindFeathers(const engine::render::gltf::scene::GltfSceneAsset&, const nlohmann::json&);
    void trackHead(const glm::mat4& bindToWorld, float dt, bool restart);
    void applyFeathers(engine::render::gltf::scene::GltfScenePose&, const glm::mat4&,
                       float dt, bool restart, double seconds);

    std::vector<Guide> guides_;
    std::vector<NeighborContact> neighbors_;
    std::size_t activeNeighborContacts_ = 0;
    glm::vec3 headSpaceWind_{0.f};
    std::vector<engine::collision::HairGuideCapsule> colliders_;
    std::vector<std::string> colliderNames_;
    std::size_t guidedFeatherCount_ = 0;
    std::size_t protectedFeatherCount_ = 0, limitedFeatherCount_ = 0;
    std::vector<FeatherBank> banks_;
    std::vector<GarmentSphere> garmentSpheres_;
    glm::vec3 garmentDirection_{0.f,1.f,0.f};
    float garmentMaxLift_ = 0.f, peakGarmentLift_ = 0.f;
    std::size_t garmentContacts_ = 0;
    std::size_t featherCount_ = 0;
    float peakBendRadians_ = 0.f;
    glm::vec3 scalpCenter_{0.f}, headPosition_{0.f};
    glm::mat3 headRotation_{1.f};
    glm::vec3 headVelocity_{0.f}, headAcceleration_{0.f}, headAngularVelocity_{0.f};
    std::vector<Control> controls_;
    std::vector<Binding> bindings_;
    glm::vec3 position_{0.f};
    glm::vec2 air_{0.f};
    int tick_ = -1, resets_ = -1;
    bool indoors_ = false;
};

} // namespace cyberpunk::field::presentation
