#include "OutskirtHairWind.h"
#include "game/field/ExplorationScene.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <numbers>
#include <stdexcept>

#include <glm/gtc/quaternion.hpp>
#include <nlohmann/json.hpp>

namespace cyberpunk::field::presentation {
namespace {
using Json = nlohmann::json;
using namespace engine::render::gltf::scene;
constexpr auto tau = 2.f * std::numbers::pi_v<float>;

float checked(float value, float low, float high, const char* name) {
    if (!std::isfinite(value) || value < low || value > high)
        throw std::invalid_argument(std::string("Invalid hair wind ") + name);
    return value;
}

float bounded(const Json& row, const char* name, float low, float high) {
    return checked(row.at(name).get<float>(), low, high, name);
}

void approach(glm::vec3& offset, glm::vec3& velocity, glm::vec3 target, float rate, float dt) {
    const float decay = std::exp(-rate * dt);
    const auto error = offset - target;
    const auto drift = velocity + rate * error;
    offset = target + (error + drift * dt) * decay;
    velocity = (velocity - rate * drift * dt) * decay;
}

glm::vec3 limited(glm::vec3 value, float maximum) {
    const float length = glm::length(value);
    return length > maximum ? value * (maximum / length) : value;
}

glm::mat3 orientation(glm::mat3 basis) {
    const auto x = glm::normalize(basis[0]);
    const auto z = glm::normalize(glm::cross(x, basis[1]));
    return {x, glm::cross(z, x), z};
}

glm::vec3 checkedPoint(const Json& value) {
    const auto xyz = value.get<std::array<float, 3>>();
    return {checked(xyz[0], -100.f, 100.f, "point"),
            checked(xyz[1], -100.f, 100.f, "point"),
            checked(xyz[2], -100.f, 100.f, "point")};
}

glm::quat segmentRotation(glm::vec3 rest, glm::vec3 posed) {
    if (glm::dot(posed, posed) < 1e-10f) return {1.f, 0.f, 0.f, 0.f};
    rest = glm::normalize(rest);
    posed = glm::normalize(posed);
    const float alignment = glm::dot(rest, posed);
    if (alignment <= -.9999f) {
        const auto axis = std::abs(rest.x) < .8f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0);
        return {0.f, glm::normalize(glm::cross(rest, axis))};
    }
    return glm::normalize(glm::quat(1.f + alignment, glm::cross(rest, posed)));
}

glm::mat4 pivotRotation(glm::quat rotation, glm::vec3 pivot, glm::vec3 movedPivot) {
    auto matrix = glm::mat4_cast(rotation);
    matrix[3] = glm::vec4(movedPivot - glm::mat3(matrix) * pivot, 1.f);
    return matrix;
}

// The feather tip has a little follow-through after a gust or turn.
void featherSpring(glm::vec3& bend, glm::vec3& velocity, glm::vec3 target, float rate, float dt) {
    constexpr float damping = .72f;
    constexpr float frequencyScale = .69397406f; // sqrt(1 - damping * damping)
    const float decayRate = rate * damping;
    const float frequency = rate * frequencyScale;
    const float angle = frequency * dt;
    const float decay = std::exp(-decayRate * dt);
    const float cosine = std::cos(angle), sine = std::sin(angle);
    const auto error = bend - target;
    const auto initial = (velocity + decayRate * error) / frequency;
    const auto displacement = (error * cosine + initial * sine) * decay;
    bend = target + displacement;
    velocity = (initial * cosine - error * sine) * (frequency * decay) - decayRate * displacement;
}
}

OutskirtHairWind::OutskirtHairWind(const GltfSceneAsset& asset, const std::filesystem::path& path) {
    if (const auto bytes = std::filesystem::file_size(path); bytes == 0 || bytes > 2 * 1024 * 1024)
        throw std::invalid_argument("Invalid hair wind profile size");
    std::ifstream stream(path, std::ios::binary);
    const auto profile = Json::parse(stream);
    if (profile.at("schema") == "phlosion-field-hair-wind-v3") bindGuides(profile);
    if (!guides_.empty() || profile.at("schema") == "phlosion-field-hair-wind-v2") {
        bindFeathers(asset, profile);
        if (const auto garment = profile.find("garment_contact"); garment != profile.end())
            bindGarment(asset, *garment);
        return;
    }
    const auto& rows = profile.at("controls");
    if (profile.at("schema") != "phlosion-field-hair-wind-v1" ||
        !rows.is_array() || rows.empty() || rows.size() > 16)
        throw std::invalid_argument("Invalid hair wind profile");

    for (const auto& row : rows) {
        auto name = row.at("joint").get<std::string>();
        if (name.empty() || std::ranges::count(asset.nodeNames, name) != 1 ||
            std::ranges::any_of(controls_, [&](const Control& c) { return c.name == name; }))
            throw std::invalid_argument("Expected a unique hair wind joint named " + name);
        const auto node = std::ranges::find(asset.nodeNames, name) - asset.nodeNames.begin();
        const auto firstBinding = bindings_.size();
        for (std::size_t primitive = 0; primitive < asset.primitives.size(); ++primitive) {
            const auto& draw = asset.primitives[primitive];
            if (draw.skinIndex < 0) continue;
            const auto& joints = asset.skins[draw.skinIndex].joints;
            const auto found = std::ranges::find(joints, node);
            if (found != joints.end())
                bindings_.push_back({primitive, static_cast<std::size_t>(found - joints.begin()),
                                     controls_.size(), draw.nodeIndex});
        }
        if (firstBinding == bindings_.size())
            throw std::invalid_argument("Hair wind joint is unused by a skinned draw: " + name);
        controls_.push_back({std::move(name), bounded(row, "displacement_at_20_m", 0.f, .1f),
                             bounded(row, "response_hz", .5f, 8.f), bounded(row, "flutter_hz", 0.f, 8.f)});
    }
    std::ranges::sort(bindings_, {}, &Binding::primitive);
}

void OutskirtHairWind::bindGuides(const Json& profile) {
    const auto& guides = profile.at("guides");
    if (!guides.is_array() || guides.empty() || guides.size() > 32)
        throw std::invalid_argument("Invalid hair guide count");
    for (const auto& row : guides) {
        auto& guide = guides_.emplace_back();
        guide.name = row.at("name").get<std::string>();
        const auto& points = row.at("points");
        if (!points.is_array() || points.size() != 3 || guide.name.empty())
            throw std::invalid_argument("Invalid hair guide");
        for (std::size_t i = 0; i < guide.chain.rest.size(); ++i)
            guide.chain.rest[i] = checkedPoint(points[i]);
        for (std::size_t i = 1; i < guide.chain.rest.size(); ++i)
            checked(glm::distance(guide.chain.rest[i], guide.chain.rest[i - 1]), .005f, .25f, "guide length");
        guide.chain.stiffness = bounded(row, "stiffness", 30.f, 400.f);
        guide.chain.damping = bounded(row, "damping", 3.f, 25.f);
        guide.windInfluence = bounded(row, "wind_influence", 0.f, 2.f);
        guide.chain.reset();
    }
    if (const auto neighbors = profile.find("neighbor_contacts"); neighbors != profile.end())
        bindNeighbors(*neighbors);
    const auto& colliders = profile.at("colliders");
    if (!colliders.is_array() || colliders.size() > 32)
        throw std::invalid_argument("Invalid hair guide collider count");
    for (const auto& row : colliders) {
        colliderNames_.push_back(row.at("name").get<std::string>());
        if (colliderNames_.back().empty()) throw std::invalid_argument("Hair guide collider needs a name");
        colliders_.push_back({checkedPoint(row.at("start")), checkedPoint(row.at("end")),
                              bounded(row, "radius_m", .002f, .25f)});
    }
}

void OutskirtHairWind::bindNeighbors(const Json& rows) {
    if (!rows.is_array() || rows.size() > 32)
        throw std::invalid_argument("Invalid hair guide neighbor count");
    const auto lookup = [&](const std::string& name) {
        const auto found = std::ranges::find(guides_, name, &Guide::name);
        if (found == guides_.end() || std::ranges::count(guides_, name, &Guide::name) != 1)
            throw std::invalid_argument("Missing or ambiguous neighboring hair guide: " + name);
        return static_cast<std::size_t>(found - guides_.begin());
    };
    for (const auto& row : rows) {
        const auto names = row.at("guides").get<std::array<std::string, 2>>();
        const auto a = lookup(names[0]), b = lookup(names[1]);
        const auto& points = row.at("points");
        if (!points.is_array() || points.size() != 2 || !points[0].is_number_unsigned() ||
            !points[1].is_number_unsigned())
            throw std::invalid_argument("Invalid neighboring hair guide points");
        const auto p = points[0].get<std::size_t>(), q = points[1].get<std::size_t>();
        if (a == b || p < 1 || p > 2 || q < 1 || q > 2)
            throw std::invalid_argument("Invalid neighboring hair guide binding");
        if (std::ranges::any_of(neighbors_, [&](const auto& pair) {
                return (pair.a == a && pair.p == p && pair.b == b && pair.q == q) ||
                       (pair.a == b && pair.p == q && pair.b == a && pair.q == p);
            }))
            throw std::invalid_argument("Duplicate neighboring hair guide binding");
        const auto rest = guides_[b].chain.rest[q] - guides_[a].chain.rest[p];
        const float distance = bounded(row, "distance_m", .006f, .20f);
        if (distance >= glm::length(rest))
            throw std::invalid_argument("Neighboring hair guides are compressed at rest");
        neighbors_.push_back({a, b, p, q, glm::normalize(rest), distance});
    }
}

void OutskirtHairWind::updateGuides(glm::vec3 wind, glm::vec3 drag, glm::vec3 turn, float dt,
                                  bool restart, double seconds) {
    if (guides_.empty() || dt <= 0.f) return;
    constexpr float step = fixedDelta * .5f;
    const int count = static_cast<int>(std::round(dt / step));
    const float strength = glm::length(wind);
    const auto direction = wind / std::max(.01f, strength);
    const auto crosswind = glm::cross(glm::vec3(0.f, 1.f, 0.f), wind);
    const float windResponse = glm::mix(.38f, 1.f, glm::smoothstep(.18f, .73f, strength));
    constexpr float gustFrequency = 3.8f;
    if (restart) for (auto& guide : guides_) guide.chain.reset();
    activeNeighborContacts_ = 0;
    std::array<std::array<glm::vec3, 2>, 32> accelerations;
    for (int i = 0; i < count; ++i) {
        const double time = seconds - (count - i - 1) * step;
        for (std::size_t index = 0; index < guides_.size(); ++index) {
            const auto& guide = guides_[index];
            const auto& chain = guide.chain;
            const float gustLag = glm::dot(chain.rest[0] - scalpCenter_, direction) * 28.f;
            const float phase = static_cast<float>(std::remainder(time * gustFrequency, tau)) - gustLag;
            auto& acceleration = accelerations[index];
            for (std::size_t j = 0; j < acceleration.size(); ++j) {
                const auto lever = chain.rest[j + 1] - scalpCenter_;
                const float wave = std::sin(phase - j * .38f);
                const auto flow = wind * (1.f + .17f * wave)
                    + crosswind * (.15f * std::sin(phase + .75f - j * .31f));
                acceleration[j] = flow * (windResponse * guide.windInfluence * (4.6f + 3.3f * j))
                    + (drag - glm::cross(turn, lever) * 1.4f) * (31.f + 17.f * j);
            }
        }
        std::size_t contacts = 0;
        for (const auto& pair : neighbors_) {
            const auto& a = guides_[pair.a].chain;
            const auto& b = guides_[pair.b].chain;
            const auto delta = b.points[pair.q] - a.points[pair.p];
            const float distance = glm::length(delta);
            const float compression = pair.distance - distance;
            if (compression <= 0.f) continue;
            ++contacts;
            const auto axis = distance > 1e-6f ? delta / distance : pair.restDirection;
            const float closing = std::max(0.f, -glm::dot(b.velocity[pair.q-1] - a.velocity[pair.p-1], axis));
            const float load = std::min(16.f, compression * 410.f + closing * 6.f *
                                        std::min(1.f, compression / .008f));
            accelerations[pair.a][pair.p-1] -= axis * load;
            accelerations[pair.b][pair.q-1] += axis * load;
        }
        activeNeighborContacts_ = std::max(activeNeighborContacts_, contacts);
        for (std::size_t index = 0; index < guides_.size(); ++index)
            guides_[index].chain.step(step, accelerations[index], colliders_);
    }
    for (auto& guide : guides_) {
        const auto& chain = guide.chain;
        guide.middleRotation = segmentRotation(chain.rest[1] - chain.rest[0], chain.points[1] - chain.points[0]);
        guide.tipRotation = segmentRotation(chain.rest[2] - chain.rest[1], chain.points[2] - chain.points[1]);
    }
}

void OutskirtHairWind::bindContactProbes(FeatherBank& bank, const Json& rows) {
    if (!rows.is_array() || rows.size() > bank.feathers.size())
        throw std::invalid_argument("Invalid hair ribbon contacts");
    for (const auto& row : rows) {
        const auto& index = row.at("ribbon");
        if (!index.is_number_unsigned() || index.get<std::size_t>() >= bank.feathers.size())
            throw std::invalid_argument("Invalid hair ribbon contact index");
        auto& feather = bank.feathers[index.get<std::size_t>()];
        const auto& samples = row.at("samples");
        if (!feather.contacts.empty() || feather.guide < 0 ||
            !samples.is_array() || samples.empty() || samples.size() > 8)
            throw std::invalid_argument("Invalid hair ribbon contact samples");
        for (const auto& sample : samples) {
            if (!sample.is_array() || sample.size() != 9)
                throw std::invalid_argument("Invalid hair ribbon contact probe");
            const auto p = sample.get<std::array<float, 9>>();
            glm::vec3 point, normal;
            for (int i = 0; i < 3; ++i) {
                point[i] = checked(p[i], -100.f, 100.f, "contact point");
                normal[i] = checked(p[i + 3], -1.f, 1.f, "contact normal");
            }
            checked(glm::length(normal), .999f, 1.001f, "contact normal length");
            const glm::vec2 weights(checked(p[7], 0.f, 1.f, "tip weight"),
                                    checked(p[8], 0.f, 1.f, "middle weight"));
            checked(weights.x + weights.y, .001f, 1.00001f, "contact weight sum");
            feather.contacts.push_back({point, glm::normalize(normal),
                                        checked(p[6], 0.f, .08f, "contact travel"), weights});
        }
        ++protectedFeatherCount_;
    }
}

float OutskirtHairWind::contactScale(Feather& feather, const glm::mat4& tip, const glm::mat4& middle,
                                     float dt, bool restart) {
    if (feather.contacts.empty()) return 1.f;
    float allowed = 1.f;
    for (const auto& probe : feather.contacts) {
        const glm::vec4 p(probe.point, 1.f);
        const auto delta = (glm::vec3(tip * p) - probe.point) * probe.weights.x
            + (glm::vec3(middle * p) - probe.point) * probe.weights.y;
        const float inward = -glm::dot(probe.normal, delta);
        if (inward > std::max(1e-6f, probe.travel))
            allowed = std::min(allowed, probe.travel / inward);
    }
    // Stop penetration immediately and ease the release as the ribbon moves
    // away. Applying the same scale to both joints keeps their shared bend.
    const float release = restart ? 1.f : 1.f - (1.f - feather.contactScale) * std::exp(-dt / .065f);
    feather.contactScale = std::min(allowed, release);
    if (allowed < .999f) ++limitedFeatherCount_;
    return feather.contactScale;
}

void OutskirtHairWind::bindFeathers(const GltfSceneAsset& asset, const Json& profile) {
    const auto& banks = profile.at("banks");
    if (!banks.is_array() || banks.empty() || banks.size() > 128)
        throw std::invalid_argument("Invalid hair wind bank count");
    std::vector<bool> bound(asset.primitives.size());
    for (const auto& data : banks) {
        FeatherBank bank;
        const auto names = data.at("draws").get<std::array<std::string, 2>>();
        const auto& rows = data.at("feathers");
        if (!rows.is_array() || rows.size() >= kMaxSkinJoints)
            throw std::invalid_argument("Invalid hair wind palette length");
        const auto guided = std::ranges::count_if(rows, [](const Json& row) {
            return row.is_array() && row.size() == 12;
        });
        const auto slots = rows.size() + guided;
        if (slots >= kMaxSkinJoints) throw std::invalid_argument("Too many hair palette slots");
        int sharedSkin = -1;
        for (std::size_t level = 0; level < names.size(); ++level) {
            const auto draw = std::ranges::find_if(asset.primitives, [&](const auto& primitive) {
                return asset.nodes[primitive.nodeIndex].name == names[level];
            });
            if (draw == asset.primitives.end() || draw->skinIndex < 0 ||
                asset.skins[draw->skinIndex].joints.size() <= slots)
                throw std::invalid_argument("Missing hair wind skin on " + names[level]);
            const auto i = static_cast<std::size_t>(draw - asset.primitives.begin());
            if (bound[i] || (level && sharedSkin != draw->skinIndex))
                throw std::invalid_argument("Invalid hair wind draw binding on " + names[level]);
            bound[i] = true;
            sharedSkin = draw->skinIndex;
            bank.draws[level] = i;
            if (level == 0) bank.meshNode = draw->nodeIndex;
        }
        if (asset.nodes[asset.primitives[bank.draws[0]].nodeIndex].defaultGlobal !=
            asset.nodes[asset.primitives[bank.draws[1]].nodeIndex].defaultGlobal)
            throw std::invalid_argument("Hair wind levels need identical draw transforms");
        bank.feathers.reserve(rows.size());
        for (const auto& row : rows) {
            const bool guidedRow = row.is_array() && row.size() == 12 && !guides_.empty();
            if (!row.is_array() || (row.size() != 10 && !guidedRow))
                throw std::invalid_argument("Invalid hair wind feather");
            const auto v = row.get<std::vector<float>>();
            glm::vec3 root(v[0], v[1], v[2]), tangent(v[3], v[4], v[5]);
            for (int i = 0; i < 3; ++i) {
                checked(root[i], -100.f, 100.f, "feather root");
                checked(tangent[i], -1.f, 1.f, "feather axis");
            }
            checked(glm::length(tangent), .999f, 1.001f, "feather axis length");
            scalpCenter_ += root;
            bank.feathers.push_back({root, glm::normalize(tangent), checked(v[6], 0.f, .6f, "feather flexion"),
                tau * checked(v[7], .5f, 8.f, "feather response"),
                checked(v[8], 0.f, 8.f, "feather flutter"), checked(v[9], 0.f, tau, "feather phase")});
            if (guidedRow) {
                const auto id = row[10].get<int>();
                if (!row[10].is_number_integer() || id < 0 || static_cast<std::size_t>(id) >= guides_.size())
                    throw std::invalid_argument("Invalid feather guide index");
                bank.feathers.back().guide = id;
                bank.feathers.back().length = checked(v[11], .02f, .35f, "feather guide length");
                ++guidedFeatherCount_;
            }
        }
        if (const auto probes = data.find("contact_probes"); probes != data.end())
            bindContactProbes(bank, *probes);
        featherCount_ += bank.feathers.size();
        banks_.push_back(std::move(bank));
    }
    if (!featherCount_)
        throw std::invalid_argument("Hair wind profile needs at least one feather");
    if (!guides_.empty() && !guidedFeatherCount_)
        throw std::invalid_argument("Hair guide profile has no bound ribbons");
    scalpCenter_ /= static_cast<float>(featherCount_);
}

void OutskirtHairWind::bindGarment(const GltfSceneAsset& asset, const Json& settings) {
    garmentDirection_ = checkedPoint(settings.at("escape_direction"));
    checked(glm::length(garmentDirection_), .99f, 1.01f, "garment escape direction");
    garmentDirection_ = glm::normalize(garmentDirection_);
    garmentMaxLift_ = bounded(settings, "max_lift_m", .001f, .05f);
    const auto low = checkedPoint(settings.at("probe_min"));
    const auto high = checkedPoint(settings.at("probe_max"));
    if (glm::any(glm::greaterThanEqual(low, high)))
        throw std::invalid_argument("Invalid hair garment probe bounds");
    const auto& zones = settings.at("spheres");
    if (!zones.is_array() || zones.empty() || zones.size() > 8)
        throw std::invalid_argument("Invalid hair garment sphere count");
    for (const auto& row : zones) {
        const auto drawName = row.at("draw").get<std::string>();
        const auto onDraw = [&](const GltfScenePrimitive& part) {
            return asset.nodes[part.nodeIndex].name == drawName;
        };
        const auto part = std::ranges::find_if(asset.primitives, onDraw);
        if (part == asset.primitives.end() || std::ranges::count_if(asset.primitives, onDraw) != 1 ||
            part->skinIndex < 0 || part->vertices.empty())
            throw std::invalid_argument("Hair garment sphere needs a skinned draw: " + drawName);
        const auto anchor = checkedPoint(row.at("anchor"));
        const auto distanceSquared = [&](const auto& vertex) {
            const auto delta = glm::vec3(vertex.x, vertex.y, vertex.z) - anchor;
            return glm::dot(delta, delta);
        };
        const auto& vertex = *std::ranges::min_element(part->vertices, {}, distanceSquared);
        if (distanceSquared(vertex) > .012f * .012f)
            throw std::invalid_argument("Hair garment anchor is too far from " + drawName);
        const std::array weights{vertex.weight0,vertex.weight1,vertex.weight2,vertex.weight3};
        const std::array joints{vertex.joint0,vertex.joint1,vertex.joint2,vertex.joint3};
        GarmentSphere sphere{static_cast<std::size_t>(part - asset.primitives.begin()), part->nodeIndex,
                             checkedPoint(row.at("center")), bounded(row, "radius_m", .004f, .075f),
                             {}, weights};
        for (std::size_t i = 0; i < joints.size(); ++i) {
            if (weights[i] <= 0.f) continue;
            sphere.joints[i] = static_cast<std::size_t>(joints[i]);
            if (sphere.joints[i] >= asset.skins[part->skinIndex].joints.size())
                throw std::invalid_argument("Invalid hair garment anchor weights on " + drawName);
        }
        garmentSpheres_.push_back(sphere);
    }
    std::size_t count = 0;
    for (auto& bank : banks_) {
        for (const auto& vertex : asset.primitives[bank.draws[0]].vertices) {
            const auto slot = static_cast<std::size_t>(vertex.joint1);
            const glm::vec3 point(vertex.x, vertex.y, vertex.z);
            if (!slot || slot > bank.feathers.size() || vertex.joint2 != 0.f || vertex.weight1 <= .08f ||
                glm::any(glm::lessThan(point, low)) || glm::any(glm::greaterThan(point, high)))
                continue;
            auto& feather = bank.feathers[slot - 1];
            if (feather.guide >= 0) continue;
            feather.garmentProbes.push_back({point, vertex.weight1});
            ++count;
        }
    }
    if (count == 0 || count > 32 * 1024)
        throw std::invalid_argument("Invalid hair garment probe count");
}

void OutskirtHairWind::separateGarment(GltfScenePose& pose, float dt, bool restart) {
    std::array<glm::vec3,8> centers;
    for (std::size_t n = 0; n < garmentSpheres_.size(); ++n) {
        const auto& sphere = garmentSpheres_[n];
        const auto& palette = pose.palettes[sphere.draw];
        const glm::vec4 local(sphere.center, 1.f);
        glm::vec4 skinned(0.f);
        float total = 0.f;
        for (std::size_t i = 0; i < sphere.joints.size(); ++i) {
            if (sphere.weights[i] <= 0.f) continue;
            skinned += palette[sphere.joints[i]] * local * sphere.weights[i];
            total += sphere.weights[i];
        }
        centers[n] = glm::vec3(pose.global[sphere.node] * (skinned + (1.f - total) * local));
    }
    const float release = restart ? 0.f : std::exp(-dt / .065f);
    garmentContacts_ = 0;
    peakGarmentLift_ = 0.f;
    for (auto& bank : banks_) {
        auto& near = pose.palettes[bank.draws[0]];
        auto& far = pose.palettes[bank.draws[1]];
        const auto& node = pose.global[bank.meshNode];
        const auto head = node * near[0];
        const auto push = glm::mat3(head) * garmentDirection_;
        const float pushScale = glm::length(push);
        if (pushScale < 1e-6f) continue;
        const auto axis = push / pushScale;
        for (std::size_t slot = 1; slot <= bank.feathers.size(); ++slot) {
            auto& feather = bank.feathers[slot-1];
            if (feather.garmentProbes.empty()) continue;
            const auto bend = node * near[slot];
            float lift = 0.f;
            for (const auto& probe : feather.garmentProbes) {
                const glm::vec4 local(probe.point, 1.f);
                const auto point = glm::vec3((1.f - probe.influence) * (head * local) +
                                              probe.influence * (bend * local));
                for (std::size_t n = 0; n < garmentSpheres_.size(); ++n) {
                    const auto delta = point - centers[n];
                    const float remaining = garmentSpheres_[n].radius * garmentSpheres_[n].radius -
                                            glm::dot(delta, delta);
                    if (remaining <= 0.f) continue;
                    const float along = glm::dot(delta, axis);
                    const float clearance = std::sqrt(remaining + along * along) - along;
                    lift = std::max(lift, clearance / (pushScale * probe.influence));
                }
            }
            feather.garmentLift = std::max(std::min(lift, garmentMaxLift_), feather.garmentLift * release);
            if (feather.garmentLift <= 1e-6f) continue;
            near[slot][3] += glm::vec4(glm::mat3(near[0]) * garmentDirection_ * feather.garmentLift, 0.f);
            far[slot] = near[slot];
            ++garmentContacts_;
            peakGarmentLift_ = std::max(peakGarmentLift_, feather.garmentLift);
        }
    }
}

void OutskirtHairWind::trackHead(const glm::mat4& bindToWorld, float dt, bool restart) {
    if (dt <= 0.f) return;
    const auto center = glm::vec3(bindToWorld * glm::vec4(scalpCenter_, 1.f));
    const auto rotation = orientation(glm::mat3(bindToWorld));
    if (restart) {
        headVelocity_ = headAcceleration_ = headAngularVelocity_ = glm::vec3(0.f);
    } else {
        const float blend = 1.f - std::exp(-dt / .055f);
        const auto velocity = limited((center - headPosition_) / dt, 7.f);
        const auto nextVelocity = glm::mix(headVelocity_, velocity, blend);
        headAcceleration_ = glm::mix(headAcceleration_,
            limited((nextVelocity - headVelocity_) / dt, 45.f), blend);
        headVelocity_ = nextVelocity;

        auto delta = glm::normalize(glm::quat_cast(rotation * glm::transpose(headRotation_)));
        if (delta.w < 0.f) delta = -delta;
        const glm::vec3 axis(delta.x, delta.y, delta.z);
        const float sine = glm::length(axis);
        glm::vec3 angularVelocity(0.f);
        if (sine > 1e-6f)
            angularVelocity = axis * (std::min(10.f, 2.f * std::atan2(sine, delta.w) / dt) / sine);
        headAngularVelocity_ = glm::mix(headAngularVelocity_, angularVelocity, blend);
    }
    headPosition_ = center;
    headRotation_ = rotation;
}

void OutskirtHairWind::applyFeathers(GltfScenePose& pose, const glm::mat4& bindToWorld,
                                    float dt, bool restart, double seconds) {
    trackHead(bindToWorld, dt, restart);
    const auto worldToBind = glm::inverse(glm::mat3(bindToWorld));
    const float speed = glm::length(air_);
    const float flowScale = 1.f / std::max(20.f, speed);
    const float windLoad = 1.10f + .42f * std::min(1.f, speed / 20.f);
    headSpaceWind_ = worldToBind * glm::vec3(air_.x, 0.f, air_.y);
    const auto localWind = headSpaceWind_ * (flowScale * windLoad);
    const auto localDrag = worldToBind * (-.85f * headVelocity_ - .065f * headAcceleration_) * flowScale;
    const auto turn = glm::transpose(headRotation_) * headAngularVelocity_ * flowScale;
    const float localSpeed = glm::length(localWind);
    const auto gustDirection = localWind / std::max(.01f, localSpeed);
    constexpr float gustRate = 3.8f;
    const float gustTime = static_cast<float>(std::remainder(seconds * gustRate, static_cast<double>(tau)));
    updateGuides(localWind, localDrag, turn, dt, restart, seconds);
    limitedFeatherCount_ = 0;
    float peakRotation = 0.f;
    for (auto& bank : banks_) {
        auto& nearPalette = pose.palettes[bank.draws[0]];
        auto& farPalette = pose.palettes[bank.draws[1]];
        const auto base = nearPalette[0];
        std::size_t nextMiddle = bank.feathers.size() + 1;
        for (std::size_t i = 0; i < bank.feathers.size(); ++i) {
            auto& feather = bank.feathers[i];
            if (restart) {
                feather.bend = glm::vec3(0.f);
                feather.velocity = glm::vec3(0.f);
            }
            const bool guided = feather.guide >= 0;
            const float bendLimit = guided ? .14f : std::min(.73f, feather.flexion * 1.65f);
            if (dt > 0.f) {
                const auto lever = feather.root - scalpCenter_ + feather.tangent * .08f;
                const auto turnDrag = -glm::cross(turn, lever) * 1.15f;
                const auto acrossAir = localWind - glm::dot(localWind, feather.tangent) * feather.tangent;
                const auto drag = localDrag + turnDrag;
                const auto acrossMotion = drag - glm::dot(drag, feather.tangent) * feather.tangent;
                const float gust = std::sin(gustTime - glm::dot(feather.root - scalpCenter_, gustDirection) * 24.f);
                const float flutter = float(std::sin(tau * feather.flutterHz * seconds + feather.phase));
                const auto twist = glm::cross(feather.tangent, acrossAir) * (.31f * flutter);
                const auto load = guided ? acrossAir * (.16f * flutter) + twist * .5f :
                    acrossAir * (1.f + .18f * gust + .20f * flutter) + twist + acrossMotion;
                const auto target = limited(load * feather.flexion, bendLimit);
                featherSpring(feather.bend, feather.velocity, target, feather.rate, dt);
                const float bendLength = glm::length(feather.bend);
                if (bendLength > bendLimit && bendLength > 0.f) {
                    const auto normal = feather.bend / bendLength;
                    feather.bend = normal * bendLimit;
                    feather.velocity -= normal * std::max(0.f, glm::dot(feather.velocity, normal));
                }
            }
            const auto rotation = glm::cross(feather.tangent, feather.bend) * .5f;
            peakRotation = std::max(peakRotation, glm::dot(rotation, rotation));
            const auto flutter = glm::normalize(glm::quat(1.f, rotation));
            glm::mat4 palette;
            if (guided) {
                const auto& guide = guides_[feather.guide];
                const auto midpoint = feather.root + feather.tangent * (feather.length * .5f);
                const auto middle = pivotRotation(guide.middleRotation, feather.root, feather.root);
                const auto movedMidpoint = glm::vec3(middle * glm::vec4(midpoint, 1.f));
                const auto tip = pivotRotation(guide.tipRotation * flutter, midpoint, movedMidpoint);
                const float scale = contactScale(feather, tip, middle, dt, restart);
                const glm::mat4 identity(1.f);
                const auto middlePalette = base * (identity + (middle - identity) * scale);
                nearPalette[nextMiddle] = farPalette[nextMiddle] = middlePalette;
                ++nextMiddle;
                palette = base * (identity + (tip - identity) * scale);
            } else {
                palette = base * pivotRotation(flutter, feather.root, feather.root);
            }
            nearPalette[i + 1] = palette;
            farPalette[i + 1] = palette;
        }
    }
    peakBendRadians_ = 2.f * std::atan(std::sqrt(peakRotation));
}

void OutskirtHairWind::apply(GltfScenePose& pose, const glm::mat4& placement,
                            int tick, int resets, bool indoors, glm::vec2 air, double seconds) {
    const glm::vec3 position(placement[3]);
    const int elapsed = tick - tick_;
    const bool restart = tick_ < 0 || elapsed < 0 || elapsed > 6 || resets_ != resets ||
                         indoors_ != indoors || glm::length(position - position_) > .55f;
    air_ = indoors ? glm::vec2(0.f) : air;
    if (!banks_.empty()) {
        const auto draw = banks_.front().draws[0];
        const auto bind = placement * pose.global[banks_.front().meshNode] * pose.palettes[draw][0];
        const auto dt = restart ? fixedDelta : fixedDelta * elapsed;
        applyFeathers(pose, bind, dt, restart, seconds);
        if (!garmentSpheres_.empty()) separateGarment(pose, dt, restart);
        tick_ = tick;
        resets_ = resets;
        indoors_ = indoors;
        position_ = position;
        return;
    }
    if (restart || elapsed) {
        const float dt = restart ? fixedDelta : fixedDelta * elapsed;
        const auto flow = air_ / std::max(20.f, glm::length(air_));
        const glm::vec3 along(flow.x, 0.f, flow.y);
        const glm::vec3 across(-flow.y, .14f * glm::length(flow), flow.x);
        for (std::size_t i = 0; i < controls_.size(); ++i) {
            auto& c = controls_[i];
            if (restart) {
                c.offset = glm::vec3(0.f);
                c.velocity = glm::vec3(0.f);
            }
            const float wave = float(std::sin(tau * c.flutterHz * seconds + 1.57 * i));
            const auto target = (along * (1.f + .10f * wave) + across * (.22f * wave)) * c.displacementAt20;
            // Exact critically damped response for a held target within this update.
            approach(c.offset, c.velocity, target, tau * c.responseHz, dt);
        }
        tick_ = tick;
        resets_ = resets;
        indoors_ = indoors;
        position_ = position;
    }

    std::size_t primitive = pose.palettes.size();
    glm::mat3 meshFromWorld(1.f);
    for (const auto& binding : bindings_) {
        if (primitive != binding.primitive) {
            primitive = binding.primitive;
            meshFromWorld = glm::inverse(glm::mat3(placement * pose.global[binding.meshNode]));
        }
        pose.palettes[primitive][binding.slot][3] +=
            glm::vec4(meshFromWorld * controls_[binding.control].offset, 0.f);
    }
}

Json OutskirtHairWind::state() const {
    if (!banks_.empty()) {
        Json result = {{"tick", tick_}, {"indoors", indoors_}, {"wind_mps", {air_.x, air_.y}},
                       {"independent_feathers", featherCount_}, {"banks", banks_.size()},
                       {"peak_bend_degrees", glm::degrees(peakBendRadians_)},
                       {"head_speed_mps", glm::length(headVelocity_)},
                       {"head_turn_radians_per_s", glm::length(headAngularVelocity_)}};
        if (!garmentSpheres_.empty()) {
            result["garment_contacts"] = garmentContacts_;
            result["garment_peak_lift_m"] = peakGarmentLift_;
        }
        if (!guides_.empty()) {
            result["guided_feathers"] = guidedFeatherCount_;
            result["protected_feathers"] = protectedFeatherCount_;
            result["active_neighbor_contacts"] = activeNeighborContacts_;
            result["head_space_wind_mps"] = {headSpaceWind_.x, headSpaceWind_.z};
            if (!neighbors_.empty()) {
                auto& gaps = result["neighbor_gaps"] = Json::array();
                for (const auto& pair : neighbors_) {
                    const auto& a = guides_[pair.a];
                    const auto& b = guides_[pair.b];
                    gaps.push_back({{"guides", {a.name,b.name}},
                                    {"m", glm::distance(a.chain.points[pair.p], b.chain.points[pair.q])}});
                }
            }
            result["contact_limited_feathers"] = limitedFeatherCount_;
            auto& rows = result["guides"] = Json::array();
            for (const auto& guide : guides_) {
                const auto& chain = guide.chain;
                Json points = Json::array(), contacts = Json::array();
                for (const auto p : chain.points) points.push_back({p.x, p.y, p.z});
                for (std::size_t j = 0; j < colliders_.size(); ++j)
                    if (chain.contacts & (std::uint32_t{1} << j)) contacts.push_back(colliderNames_[j]);
                rows.push_back({{"name", guide.name}, {"points", std::move(points)}, {"contacts", std::move(contacts)},
                                {"mid_offset_m", glm::distance(chain.points[1], chain.rest[1])},
                                {"tip_offset_m", glm::distance(chain.points[2], chain.rest[2])},
                                {"clearance_m", chain.clearance(colliders_)}});
            }
        }
        return result;
    }
    Json joints = Json::array();
    for (const auto& control : controls_)
        joints.push_back({{"joint", control.name}, {"offset_m", {control.offset.x, control.offset.y, control.offset.z}}});
    return {{"tick", tick_}, {"indoors", indoors_}, {"wind_mps", {air_.x, air_.y}},
            {"bindings", bindings_.size()}, {"controls", std::move(joints)}};
}

} // namespace cyberpunk::field::presentation
