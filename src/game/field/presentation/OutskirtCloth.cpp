#include "OutskirtCloth.h"
#include "game/field/ExplorationScene.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <unordered_map>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <nlohmann/json.hpp>

namespace cyberpunk::field::presentation {
namespace {
using Json = nlohmann::json;
using namespace engine::render::gltf::scene;

float bounded(float value, float min, float max, const char* field) {
    if (!std::isfinite(value) || value < min || value > max)
        throw std::invalid_argument(std::string("Invalid field cloth ") + field);
    return value;
}

glm::vec3 vector(const Json& value) {
    const auto parts = value.get<std::array<float, 3>>();
    return {bounded(parts[0], -10.f, 10.f, "position"),
            bounded(parts[1], -10.f, 10.f, "position"),
            bounded(parts[2], -10.f, 10.f, "position")};
}

glm::vec3 point(const glm::mat4& transform, glm::vec3 value) {
    return glm::vec3(transform * glm::vec4(value, 1.f));
}

void count(const Json& list, std::size_t limit, const char* field) {
    if (!list.is_array() || list.empty() || list.size() > limit)
        throw std::invalid_argument(std::string("Invalid field cloth ") + field);
}
}

OutskirtCloth::OutskirtCloth(const GltfSceneAsset& asset, const std::filesystem::path& path) {
    const auto bytes = std::filesystem::file_size(path);
    if (bytes == 0 || bytes > 1024 * 1024) throw std::invalid_argument("Invalid field cloth profile size");
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("Could not open field cloth profile");
    const Json profile = Json::parse(file);
    if (profile.at("schema") != "phlosion-field-cloth-v1") throw std::invalid_argument("Unknown field cloth profile");
    const auto& settings = profile.at("settings");
    gravity_ = bounded(settings.at("gravity"), 0.f, 30.f, "gravity");
    strength_ = bounded(settings.at("render_strength"), 0.f, 1.f, "render strength");
    windResponse_ = bounded(settings.value("wind_response", 0.f), 0.f, 2.f, "wind response");
    turnLag_ = glm::radians(bounded(settings.value("turn_lag_degrees", 14.f), 0.f, 90.f, "turn lag"));
    renderClearance_ = bounded(settings.value("render_clearance", 0.f), 0.f, .08f, "render clearance");
    surfaceSmoothing_ = bounded(settings.value("surface_smoothing", 0.f), 0.f, .8f, "surface smoothing");

    std::unordered_map<std::string, std::uint32_t> names;
    const auto invalid = static_cast<std::uint32_t>(asset.nodes.size());
    for (std::uint32_t i = 0; i < asset.nodes.size(); ++i) {
        const auto [entry, inserted] = names.try_emplace(asset.nodes[i].name, i);
        if (!inserted) entry->second = invalid;
    }
    const auto lookup = [&](const std::string& name) {
        const auto it = names.find(name);
        if (name.empty() || it == names.end() || it->second == invalid)
            throw std::invalid_argument("Expected a unique field cloth node named " + name);
        return it->second;
    };
    std::set<std::uint32_t> animated;
    const auto readInfluences = [&](const Json& list, auto resolve) {
        count(list, 8, "weights");
        float total = 0.f;
        std::vector<Influence> result;
        for (const auto& row : list) {
            if (!row.is_array() || row.size() != 2) throw std::invalid_argument("Invalid field cloth weight");
            const float weight = bounded(row[1], 0.f, 1.f, "weight");
            result.push_back({resolve(row[0]), weight});
            total += weight;
        }
        if (std::abs(total - 1.f) > .001f) throw std::invalid_argument("Field cloth weights must sum to one");
        for (auto& entry : result) entry.weight /= total;
        return result;
    };
    const auto& particles = profile.at("particles");
    count(particles, 2048, "particles");
    std::vector<float> travel;
    for (const auto& row : particles) {
        travel.push_back(bounded(row.at("travel"), 0.f, 2.f, "travel"));
        pinned_ += travel.back() == 0.f;
        particles_.push_back({vector(row.at("rest")), readInfluences(row.at("weights"), [&](const Json& name) {
            const auto node = lookup(name.get<std::string>());
            animated.insert(node);
            return node;
        })});
    }
    if (pinned_ == 0 || pinned_ == particles_.size())
        throw std::invalid_argument("Field cloth needs pinned and moving particles");
    const auto& constraints = profile.at("links");
    count(constraints, 24000, "links");
    std::vector<engine::collision::ClothLink> links;
    for (const auto& edge : constraints) {
        if (!edge.is_array() || edge.size() != 3) throw std::invalid_argument("Invalid field cloth edge");
        links.push_back({edge[0].get<std::uint32_t>(), edge[1].get<std::uint32_t>(), edge[2].get<float>()});
    }
    linkCount_ = links.size();
    const auto& colliders = profile.at("capsules");
    count(colliders, 64, "capsules");
    for (const auto& row : colliders) {
        const auto joint = lookup(row.at("joint").get<std::string>());
        animated.insert(joint);
        const auto radius = bounded(row.at("radius"), .001f, .5f, "capsule radius");
        colliders_.push_back({joint, {vector(row.at("a")), vector(row.at("b")), radius}});
    }

    const auto& bindings = profile.at("bindings");
    count(bindings, 1024, "bindings");
    std::set<std::pair<std::size_t, std::size_t>> unique;
    for (const auto& row : bindings) {
        const auto name = row.at("node").get<std::string>();
        const auto jointName = row.at("joint").get<std::string>();
        const auto node = lookup(name);
        const auto joint = lookup(jointName);
        const auto belongs = [node](const auto& primitive) { return primitive.nodeIndex == static_cast<int>(node); };
        const auto primitive = std::ranges::find_if(asset.primitives, belongs);
        if (primitive == asset.primitives.end() || primitive->skinIndex < 0 ||
            std::find_if(std::next(primitive), asset.primitives.end(), belongs) != asset.primitives.end())
            throw std::invalid_argument("Field cloth needs one skinned primitive for " + name);
        const auto& skin = asset.skins[primitive->skinIndex];
        const auto found = std::ranges::find(skin.joints, joint);
        if (found == skin.joints.end()) throw std::invalid_argument("Field cloth joint is missing from " + name);
        const auto part = static_cast<std::size_t>(primitive - asset.primitives.begin());
        const auto slot = static_cast<std::size_t>(found - skin.joints.begin());
        if (!unique.emplace(part, slot).second) throw std::invalid_argument("Repeated field cloth palette binding");
        Binding binding{name, jointName, part, slot, node, readInfluences(row.at("samples"), [&](const Json& value) {
            const auto index = value.get<std::uint32_t>();
            if (index >= particles_.size()) throw std::invalid_argument("Field cloth particle index is out of range");
            return index;
        }), {}, {}};
        if (renderClearance_ > 0.f) {
            std::vector<MeshSample> available;
            for (const auto& vertex : primitive->vertices) {
                const std::array<std::uint32_t, 4> indices{static_cast<std::uint32_t>(vertex.joint0),
                    static_cast<std::uint32_t>(vertex.joint1), static_cast<std::uint32_t>(vertex.joint2),
                    static_cast<std::uint32_t>(vertex.joint3)};
                const std::array weights{vertex.weight0,vertex.weight1,vertex.weight2,vertex.weight3};
                MeshSample point{{vertex.x,vertex.y,vertex.z},{}};
                float influence = 0.f;
                for (std::size_t i = 0; i < indices.size(); ++i) {
                    point.joints[i] = {indices[i], weights[i]};
                    if (indices[i] == slot) influence += weights[i];
                }
                if (influence >= .20f) available.push_back(point);
            }
            // Farthest-point sampling covers the whole influenced area, even
            // where the export orders the two sides of the material together.
            std::vector<float> separation(available.size(), std::numeric_limits<float>::max());
            std::size_t next = 0;
            while (binding.contactPoints.size() < 12 && !available.empty()) {
                const auto& sample = available[next];
                binding.contactPoints.push_back(sample);
                for (std::size_t i = 0; i < available.size(); ++i) {
                    const auto diff = sample.position - available[i].position;
                    separation[i] = std::min(separation[i], glm::dot(diff,diff));
                }
                const auto furthest = std::ranges::max_element(separation);
                if (*furthest <= 1.e-10f) break;
                next = static_cast<std::size_t>(furthest - separation.begin());
            }
        }
        bindings_.push_back(std::move(binding));
    }
    if (surfaceSmoothing_ > 0.f) {
        std::map<std::size_t, std::map<std::uint32_t, std::uint32_t>> paletteBindings;
        std::vector<std::map<std::uint32_t, float>> adjacent(bindings_.size());
        for (std::uint32_t i = 0; i < bindings_.size(); ++i) {
            const auto& binding = bindings_[i];
            paletteBindings[binding.primitive].emplace(static_cast<std::uint32_t>(binding.slot), i);
        }
        for (const auto& [primitive, slots] : paletteBindings) {
            for (const auto& vertex : asset.primitives[primitive].vertices) {
                const std::array bones{vertex.joint0,vertex.joint1,vertex.joint2,vertex.joint3};
                const std::array weights{vertex.weight0,vertex.weight1,vertex.weight2,vertex.weight3};
                for (std::size_t a = 0; a < bones.size(); ++a) {
                    if (weights[a] < .01f) continue;
                    const auto one = slots.find(static_cast<std::uint32_t>(bones[a]));
                    if (one == slots.end()) continue;
                    for (std::size_t b = a + 1; b < bones.size(); ++b) {
                        if (weights[b] < .01f) continue;
                        const auto two = slots.find(static_cast<std::uint32_t>(bones[b]));
                        if (two == slots.end() || one->second == two->second) continue;
                        const float share = std::min(weights[a], weights[b]);
                        adjacent[one->second][two->second] += share;
                        adjacent[two->second][one->second] += share;
                    }
                }
            }
        }
        for (std::size_t i = 0; i < bindings_.size(); ++i) {
            float total = 0.f;
            for (const auto& [neighbor, weight] : adjacent[i]) total += weight;
            for (const auto& [neighbor, weight] : adjacent[i])
                bindings_[i].neighbors.push_back({neighbor, weight / total});
        }
    }
    if (const auto seams = profile.find("seam_pairs"); seams != profile.end()) {
        count(*seams, 128, "seam pairs");
        seamClearance_ = bounded(settings.value("seam_clearance", 0.f), -.01f, .008f, "seam clearance");
        protectSeamContacts_ = settings.value("protect_seam_contacts", false) && renderClearance_ > 0.f;
        for (const auto& list : *seams) {
            count(list, 8, "seam weights");
            SeamPair pair;
            float weightSquared = 0.f, positive = 0.f, negative = 0.f;
            std::set<std::uint32_t> uniqueIndices;
            for (const auto& term : list) {
                if (!term.is_array() || term.size() != 2)
                    throw std::invalid_argument("Invalid field cloth seam weight");
                const auto index = term[0].get<std::uint32_t>();
                if (index >= bindings_.size() || !uniqueIndices.insert(index).second)
                    throw std::invalid_argument("Invalid field cloth seam binding");
                const float weight = bounded(term[1], -1.f, 1.f, "seam weight");
                positive += std::max(0.f, weight);
                negative += std::max(0.f, -weight);
                weightSquared += weight * weight;
                pair.influences.push_back({index, weight});
            }
            if (positive < .1f || negative < .1f || positive > 1.001f || negative > 1.001f)
                throw std::invalid_argument("Field cloth seam needs weights on both panels");
            pair.inverseWeightSquared = 1.f / weightSquared;
            seams_.push_back(std::move(pair));
        }
    }
    rawDisplacements_.resize(bindings_.size());
    displacements_.resize(bindings_.size());
    if (protectSeamContacts_) {
        seamBase_.resize(bindings_.size());
        seamContacts_.resize(bindings_.size());
    }
    joints_.assign(animated.begin(), animated.end());
    bindInverse_.resize(asset.nodes.size());
    transforms_.resize(asset.nodes.size());
    for (const auto index : joints_) {
        const auto& bind = asset.nodes[index].defaultGlobal;
        const float determinant = glm::determinant(bind);
        if (!std::isfinite(determinant) || std::abs(determinant) < 1.e-12f)
            throw std::invalid_argument("Invalid field cloth joint bind transform");
        bindInverse_[index] = glm::inverse(bind);
    }
    targets_.resize(particles_.size());
    capsules_.resize(colliders_.size());
    patch_ = std::make_unique<engine::collision::ClothPatch>(std::move(travel), std::move(links),
        engine::collision::ClothPatchSettings{
            bounded(settings.at("damping"), .1f, 40.f, "damping"),
            bounded(settings.at("follow"), .1f, 400.f, "animation follow"),
            bounded(settings.at("max_speed"), .1f, 10.f, "maximum speed"),
            settings.at("substeps").get<int>(), settings.at("iterations").get<int>(),
            settings.value("preserve_authored_contact", false)});
}

std::size_t OutskirtCloth::guardSeams(glm::vec3 axis) {
    std::size_t corrections = 0;
    // The signed weights measure how much the two visible lips move toward
    // one another. Keep a little clearance while allowing shared motion.
    for (int pass = 0; pass < 2; ++pass) {
        for (const auto& seam : seams_) {
            float relative = 0.f;
            for (const auto& influence : seam.influences)
                relative += influence.weight * glm::dot(displacements_[influence.index], axis);
            if (relative >= seamClearance_) continue;
            const auto correction = axis * std::min(.01f, (seamClearance_ - relative) * seam.inverseWeightSquared);
            for (const auto& influence : seam.influences)
                displacements_[influence.index] += correction * influence.weight;
            ++corrections;
        }
    }
    return corrections;
}

void OutskirtCloth::apply(GltfScenePose& pose, const glm::mat4& placement, int tick, int resets, bool indoors, glm::vec2 wind) {
    const glm::vec3 position = glm::vec3(placement[3]);
    const glm::vec3 forward = glm::vec3(placement[2]);
    wind_ = indoors ? glm::vec2(0.f) : wind;
    const int elapsed = tick - tick_;
    const bool reset = tick_ < 0 || elapsed < 0 || elapsed > 6 || resets != resets_ ||
                       indoors != indoors_ || glm::length(position - position_) > .55f;
    if (reset || elapsed > 0) {
        for (const auto joint : joints_) transforms_[joint] = placement * pose.global[joint] * bindInverse_[joint];
        for (std::size_t i = 0; i < particles_.size(); ++i) {
            const auto& particle = particles_[i];
            glm::vec3 deformed(0.f);
            for (const auto& influence : particle.joints)
                deformed += point(transforms_[influence.index], particle.rest) * influence.weight;
            targets_[i] = deformed;
        }
        for (std::size_t i = 0; i < colliders_.size(); ++i) {
            const auto& collider = colliders_[i];
            const auto& transform = transforms_[collider.joint];
            capsules_[i] = {point(transform, collider.bind.a), point(transform, collider.bind.b), collider.bind.radius};
        }
        transport_ = 0.f;
        if (reset) {
            patch_->reset(targets_);
            ++restarts_;
        } else {
            const float turn = std::atan2(glm::cross(forward_, forward).y, glm::dot(forward_, forward));
            if (std::abs(turn) > turnLag_) {
                transport_ = turn - std::copysign(turnLag_, turn);
                const auto rotation = glm::mat3(glm::rotate(glm::mat4(1.f), transport_, glm::vec3(0.f, 1.f, 0.f)));
                patch_->transport(position_, rotation);
                ++transports_;
            }
            const auto breeze = glm::clamp(wind_, glm::vec2(-15.f), glm::vec2(15.f));
            const glm::vec3 acceleration(breeze.x * windResponse_, -gravity_, breeze.y * windResponse_);
            patch_->advance(cyberpunk::field::fixedDelta, targets_, capsules_, acceleration, elapsed);
        }
        tick_ = tick;
        resets_ = resets;
        indoors_ = indoors;
        position_ = position;
        forward_ = forward;
    }

    const auto positions = patch_->positions();
    for (std::size_t i = 0; i < bindings_.size(); ++i) {
        glm::vec3 delta(0.f);
        for (const auto& influence : bindings_[i].samples)
            delta += (positions[influence.index] - targets_[influence.index]) * influence.weight;
        rawDisplacements_[i] = delta * strength_;
    }
    guarded_ = 0;
    for (std::size_t i = 0; i < bindings_.size(); ++i) {
        const auto& binding = bindings_[i];
        glm::vec3 worldDelta = rawDisplacements_[i];
        for (const auto& neighbor : binding.neighbors)
            worldDelta += (rawDisplacements_[neighbor.index] - rawDisplacements_[i]) * (neighbor.weight * surfaceSmoothing_);
        if (!binding.contactPoints.empty() && (protectSeamContacts_ || glm::dot(worldDelta,worldDelta) > 1.e-12f)) {
            const auto meshTransform = placement * pose.global[binding.meshNode];
            std::array<glm::vec3, 12> contacts{};
            const auto& palette = pose.palettes[binding.primitive];
            for (std::size_t sampleIndex = 0; sampleIndex < binding.contactPoints.size(); ++sampleIndex) {
                const auto& sample = binding.contactPoints[sampleIndex];
                glm::vec3 skin(0.f);
                float total = 0.f;
                for (const auto& joint : sample.joints) {
                    if (joint.weight <= .00001f) continue;
                    skin += point(palette[joint.index], sample.position) * joint.weight;
                    total += joint.weight;
                }
                if (total < .999f) skin += sample.position * (1.f - total);
                contacts[sampleIndex] = point(meshTransform, skin);
            }
            if (protectSeamContacts_) seamContacts_[i] = contacts;
            const auto limited = engine::collision::limitClothSkinDisplacement(
                worldDelta, std::span(contacts).first(binding.contactPoints.size()), capsules_, renderClearance_);
            const auto change = limited - worldDelta;
            guarded_ += glm::dot(change, change) > 1.e-9f;
            worldDelta = limited;
        }
        displacements_[i] = worldDelta;
    }
    if (protectSeamContacts_) seamBase_ = displacements_;
    guardedSeams_ = seams_.empty() ? 0 : guardSeams(glm::normalize(glm::vec3(placement[0])));
    seamContactsGuarded_ = 0;
    for (std::size_t i = 0; i < bindings_.size(); ++i) {
        auto& binding = bindings_[i];
        if (protectSeamContacts_ && guardedSeams_ && !binding.contactPoints.empty()) {
            const auto seamMotion = displacements_[i] - seamBase_[i];
            if (glm::dot(seamMotion, seamMotion) > 1.e-12f) {
                auto contacts = std::span(seamContacts_[i]).first(binding.contactPoints.size());
                for (auto& contact : contacts) contact += seamBase_[i];
                const auto checked = engine::collision::limitClothSkinDisplacement(
                    seamMotion, contacts, capsules_, renderClearance_, true);
                seamContactsGuarded_ += glm::dot(checked - seamMotion, checked - seamMotion) > 1.e-12f;
                displacements_[i] = seamBase_[i] + checked;
            }
        }
        const auto meshTransform = placement * pose.global[binding.meshNode];
        binding.delta = glm::inverse(glm::mat3(meshTransform)) * displacements_[i];
    }
    for (const auto& binding : bindings_)
        pose.palettes[binding.primitive][binding.slot][3] += glm::vec4(binding.delta, 0.f);
}

Json OutskirtCloth::state(bool includeOffsets) const {
    const auto& metrics = patch_->metrics();
    Json result{{"particles", particles_.size()}, {"pinned", pinned_}, {"links", linkCount_},
        {"capsules", colliders_.size()}, {"bindings", bindings_.size()}, {"tick", tick_}, {"restarts", restarts_},
        {"wind_mps", {wind_.x, wind_.y}},
        {"contacts", metrics.contacts}, {"peak_offset_m", metrics.peakOffset}, {"peak_pin_error_m", metrics.peakPinError},
        {"peak_travel_ratio", metrics.peakTravelRatio}, {"peak_travel_overshoot_m", metrics.peakTravelOvershoot},
        {"peak_edge_strain", metrics.peakEdgeStrain}, {"turn_transports", transports_}, {"turn_transport_radians", transport_},
        {"guarded_bindings", guarded_}, {"seam_corrections", guardedSeams_}, {"guarded_seam_contacts", seamContactsGuarded_}, {"surface_smoothing", surfaceSmoothing_}};
    if (includeOffsets) {
        auto& offsets = result["skin_offsets"] = Json::array();
        for (const auto& b : bindings_)
            offsets.push_back({{"node", b.node}, {"joint", b.joint}, {"translation", {b.delta.x,b.delta.y,b.delta.z}}});
    }
    return result;
}

} // namespace cyberpunk::field::presentation
