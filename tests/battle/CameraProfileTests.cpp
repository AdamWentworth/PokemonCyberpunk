#include "game/battle/presentation/BattleWazaCamera.h"

#include <nlohmann/json.hpp>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>

using namespace cyberpunk::battle::presentation;
using Json = nlohmann::json;

static void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

static glm::vec3 vec(const Json& value) {
    return {value.at(0).get<float>(), value.at(1).get<float>(), value.at(2).get<float>()};
}

int main(int argc, char** argv) {
    try {
        check(argc == 3, "Expected scene and numeric fixture paths");
        const auto scene = Json::parse(std::ifstream(argv[1]));
        const auto fixtures = Json::parse(std::ifstream(argv[2]));
        const auto& profiles = scene.at("move_camera_sequences");
        check(profiles.size() == 13, "All supported moves need camera profiles");
        for (const char* id : {"growl", "tail-whip"}) {
            const auto& status = profiles.at(id);
            check(status.size() == 1 && status[0].at("flags") == 0x848 &&
                  status[0].at("template_index") == (std::string_view(id)=="growl"?1:0) && status[0].at("subject") == "actor" &&
                  status[0].at("start_tick") == (std::string_view(id)=="growl"?32:64),
                  "Caster-only status effect lost its owner camera binding");
        }
        // Tackle deliberately reuses the physical/damage policy; this is an
        // authored binding, separate from the eight source-survey bindings.
        const auto& tackle = profiles.at("tackle");
        check(tackle.size() == 2 && tackle[0].at("flags") == 0x848 &&
              tackle[1].at("flags") == 0x848 && tackle[0].at("template_index") == 2 &&
              tackle[1].at("template_index") == 8 && tackle[0].at("subject") == "actor" &&
              tackle[1].at("subject") == "recipient" && tackle[1].at("requires_hit") &&
              tackle[0].at("start_tick") == 32 && tackle[1].at("start_tick") == 96,
              "Tackle lost its physical-to-recipient camera binding");
        // Flags/template bindings are source-derived; ticks retain game pacing.
        struct Profile { const char* id; std::uint32_t first, last; int firstTemplate, lastTemplate; };
        constexpr std::array<Profile, 10> expected{{
            {"bite", 0x201048, 0x200848, 2, 8}, {"confusion", 0x200848, 0x48, 1, 8},
            {"quick-attack", 0x848, 0x848, 2, 8}, {"swift", 0x78, 0x78, 1, 8},
            {"moonlight", 0x868, 0x868, 0, 0}, {"morning-sun", 0x200858, 0x200858, 0, 0},
            {"helping-hand", 0x78, 0x78, 1, 0}, {"reflect", 0xA4A, 0xA4A, 0, 0},
            {"headbutt",0x78,0x78,2,8},{"struggle",0x78,0x78,2,8}}};
        for (const auto& p : expected) {
            const auto& cues = profiles.at(p.id);
            check(cues.front().at("flags") == p.first && cues.back().at("flags") == p.last &&
                  cues.front().at("template_index") == p.firstTemplate &&
                  cues.back().at("template_index") == p.lastTemplate, "Source phase binding changed");
        }
        check(profiles.at("reflect").back().at("simultaneous_group") &&
              profiles.at("swift").back().at("simultaneous_group"), "Preserve simultaneous group policy");
        check(profiles.at("quick-attack").back().at("start_tick") == 176 &&
              profiles.at("swift").back().at("start_tick") == 223, "Preserve game pacing");
        for (int actor = 0; actor < 4; ++actor) {
            const auto& templates = scene.at("actors").at(actor).at("camera_templates");
            check(templates.size() == 4, "Each actor needs idle, special, physical and damage templates");
            for (const auto& t : templates) {
                const int count = t.at("count");
                check(t.at("movement_frames") == t.at("markers").at(count >= 3 ? count-2 : count-1),
                      "Eye duration must use the sequence's movement marker");
            }
        }
        for (const auto& f : fixtures.at("fixtures")) {
            BattleWazaNativeCameraInput input;
            input.sequenceFlags = f.at("flags");
            input.modelId = f.at("model_id");
            input.ownerSignedByte76 = f.at("side");
            input.classifier = f.at("classifier");
            input.origin = vec(f.at("position"));
            input.modelPositionZ = input.origin.z;
            input.modelYaw = f.at("yaw");
            input.boundMinY = f.at("min_y");
            input.boundMaxY = f.at("max_y");
            input.boundExtent = vec(f.at("extent"));
            input.sourceUnitsToWorld = 1.0f;
            input.cameraTemplate = {f.at("template_index"), f.at("template_count"),
                f.at("markers").get<std::array<int, 3>>(), f.at("movement_frames")};
            BattleWazaCameraRandom random;
            random.reset(f.at("seed"));
            random.previousMotion = f.at("previous");
            const auto shot = makeBattleWazaNativeCameraShot(input, random);
            check(shot.motion == f.at("mode") && shot.durationFrames == f.at("duration_frames") &&
                  random.state == f.at("rng_after") && random.drawCount == f.at("rng_draws"),
                  "Native initialization/RNG mismatch");
            for (const auto& s : f.at("samples")) {
                const auto pose = sampleBattleWazaNativeCameraShot(shot,
                    s.at("eye_seconds"), s.at("lens_seconds"), input.origin, 1.28f);
                check(glm::length(pose.position - vec(s.at("eye"))) < 1e-4f,
                      "Native callback eye mismatch");
                check(std::abs(pose.verticalFovDegrees - s.at("fov").get<float>()) < 2e-4f,
                      "Native callback lens mismatch");
            }
        }
        std::cout << "PASS ten source profiles, three authored bindings and eleven native fixtures\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
