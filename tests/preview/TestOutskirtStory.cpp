#include "OutskirtStory.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <chrono>
#include <algorithm>
#include "engine/render/gltf/GltfSceneAsset.h"

using namespace cyberpunk::preview;
using json = nlohmann::json;
void check(bool value, const std::string& error) { if (!value) throw std::runtime_error(error); }
int main(int argc, char** argv) {
    if (argc != 2 && argc != 3) return 2;
    const auto temp = std::filesystem::temp_directory_path() /
        ("cyberpunk-story-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    check(std::filesystem::create_directory(temp), "temporary test directory already exists");
    try {
        std::ifstream file(argv[1]); const auto authored = json::parse(file);
        json dialogue{{"schema", "cyberpunk-outskirt-dialogue-v1"},
            {"source_archive_sha256", authored.at("source_archive_sha256")},
            {"messages", {{"20829", {{"speaker", "Folly"}, {"pages", {"First page."}}}},
                          {"20806", {{"speaker", "Trudly"}, {"pages", {"Second page.", "Last page."}}}}}}};
        { std::ofstream out(temp / "dialogue.json"); out << dialogue; }
        const auto definition = loadOutskirtStory(argv[1], temp.string());
        OutskirtStory story(definition);
        check(story.pending() && !story.active() && story.text().empty(), "scene must wait for approach");
        check(story.actors().size() == 3 && story.actors()[0].visible && !story.actors()[1].visible,
            "parked truck exists before approach, actors remain in the stand");
        for (int i=0;i<600;++i) story.tick(false,true);
        check(story.state()["step_tick"] == 0 && !story.tryStart(definition->wesSpawn), "idle spawn cannot trigger scene");
        check(!story.tryStart(definition->triggerCenter+glm::vec3(0,3,0)), "trigger excludes other elevations");
        check(story.tryStart(definition->triggerCenter) && story.active(), "approach starts scene");
        check(!story.tryStart(definition->triggerCenter), "trigger cannot restart active scene");
        auto advance = [&] { story.tick(false, true); story.tick(true, true); };
        for (int i = 0; i < 420; ++i) story.tick(false, true);
        check(story.state()["step"] == "folly-gesture", "timed exit boundary");
        for (int i = 0; i < 30; ++i) story.tick(false, true);
        advance(); check(story.waiting(), "reveal first page");
        advance(); check(story.state()["step"] == "trudly-gesture", "first confirmation");
        for (int i = 0; i < 60; ++i) story.tick(false, true);
        advance(); advance(); check(story.state()["page"] == 1, "dialogue page boundary");
        advance(); advance(); check(story.state()["step"] == "board-truck", "boarding boundary");
        for (int i = 0; i < 200; ++i) story.tick(false, true);
        const auto actors = story.actors();
        check(actors[1].attached && actors[2].attached, "both seated actors follow the truck");
        for (int i = 0; i < 120; ++i) story.tick(false, true);
        check(story.state()["step"] == "drive-away", "truck departure");
        for (int i = 0; i < 244; ++i) story.tick(false, true);
        check(!story.active() && story.actors().empty(), "completion removes departure cast");
        check(!story.tryStart(definition->triggerCenter), "completion cannot retrigger on proximity");
        story.reset();
        check(story.pending() && !story.active(), "replay rearms proximity instead of cutting immediately");
        story.restart(); story.tick(false, false);
        check(story.state()["step_tick"] == 0 && story.state()["play_count"] == 2, "replay and pause");
        story.skip(); check(!story.active() && story.state()["skipped"] == true, "skip");
        for (int variant = 0; variant < 7; ++variant) {
            auto invalid = authored;
            if (variant == 0) invalid["steps"][0]["camera"] = "missing";
            if (variant == 1) invalid["steps"][0]["actors"][0]["keys"][0]["tick"] = 2;
            if (variant == 2) invalid["actors"][0]["model"] = "../escape.glb";
            if (variant == 3) invalid["steps"][0]["actors"][0]["keys"][0]["attached"] = true;
            if (variant == 4) invalid["cameras"]["exit"]["rotation_radians"][2] = .1;
            if (variant == 5) invalid["trigger"]["radius"] = -1;
            if (variant == 6) invalid["wes_spawn"] = invalid["trigger"]["center"];
            { std::ofstream out(temp / "invalid.json"); out << invalid; }
            bool rejected = false;
            try { loadOutskirtStory((temp / "invalid.json").string(), temp.string()); }
            catch (const std::exception&) { rejected = true; }
            check(rejected, "invalid scene accepted");
        }
        if (argc == 3) {
            using namespace engine::render::gltf::scene;
            const auto real = loadOutskirtStory(argv[1],argv[2]);
            OutskirtStory scene(real); scene.tryStart(real->triggerCenter);
            for(int tick=0;tick<100;++tick) scene.tick(false,true);
            const auto folly = scene.actors()[1];
            std::shared_ptr<const GltfSceneAsset> model; std::string error;
            check(loadGltfSceneAsset(real->actors[1].model,model,&error),error);
            // The previous clip moved Folly across the scene with no stride.
            // Measure both actual sampled foot joints over the selected cycle.
            for(const char* foot : {"Bone_18","Bone_23"}) {
                int joint=-1;
                for(std::size_t i=0;i<model->nodes.size();++i) if(model->nodes[i].name==foot) joint=static_cast<int>(i);
                check(joint>=0,"missing Folly foot joint");
                float low=1000,high=-1000;
                for(int sample=0;sample<30;++sample) {
                    GltfScenePose pose;
                    check(sampleGltfScenePose(model,model->animations[folly.clip].durationSec*sample/30,
                        folly.clip,pose,&error),error);
                    const float z=pose.global[joint][3].z;
                    low=std::min(low,z); high=std::max(high,z);
                }
                check(high-low>.25f,"Folly locomotion must swing both feet, not glide");
            }
            std::cout << "Recovered Folly foot-stride contract passed\n";
        }
        std::filesystem::remove_all(temp);
        std::cout << "Outskirt narrative contracts passed\n"; return 0;
    } catch (const std::exception& e) {
        std::filesystem::remove_all(temp);
        std::cerr << e.what() << '\n'; return 1;
    }
}
