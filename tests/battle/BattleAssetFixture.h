#pragma once

#include <nlohmann/json.hpp>
#include <bit>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

namespace cyberpunk::battle::test {
namespace fs = std::filesystem;
// A triangle and nine named, ten-second clips exercise the real importer and
// game binding boundary without a renderer or private model data.
inline nlohmann::json model(const fs::path& output) {
    const std::vector<float> data{0,0,0, 1,0,0, 0,1,0, 0,10, 0,0,0, 0,1,0};
    std::ofstream binary(output / "model.bin", std::ios::binary);
    for (float value : data) {
        const auto bits = std::bit_cast<std::uint32_t>(value);
        for (int shift = 0; shift < 32; shift += 8) binary.put(static_cast<char>(bits >> shift));
    }
    if (!binary.good()) throw std::runtime_error("Could not write test model");
    nlohmann::json document = {
        {"asset", {{"version", "2.0"}}},
        {"buffers", {{{"uri", "model.bin"}, {"byteLength", data.size()*4}}}},
        {"bufferViews", {{{"buffer",0},{"byteOffset",0},{"byteLength",36}},
                         {{"buffer",0},{"byteOffset",36},{"byteLength",8}},
                         {{"buffer",0},{"byteOffset",44},{"byteLength",24}}}},
        {"accessors", {{{"bufferView",0},{"componentType",5126},{"count",3},{"type","VEC3"},
                         {"min",{0,0,0}},{"max",{1,1,0}}},
                        {{"bufferView",1},{"componentType",5126},{"count",2},{"type","SCALAR"},
                         {"min",{0}},{"max",{10}}},
                        {{"bufferView",2},{"componentType",5126},{"count",2},{"type","VEC3"}}}},
        {"meshes", {{{"primitives", {{{"attributes", {{"POSITION",0}}}}}}}}},
        {"scene",0}, {"scenes", {{{"nodes",{0,1,2,3,4,5,6,7,8}}}}},
        {"nodes", nlohmann::json::array()}, {"animations", nlohmann::json::array()}
    };
    for (const char* name : {"mesh", "Bone_42", "Bone_62", "Bone_53", "Bone_59",
                             "Bone_25", "Bone_06", "Bone_44", "Bone_20"})
        document["nodes"].push_back({{"name",name},{"mesh",0}});
    for (const char* name : {"idle","gesture","physical","special","damage","faint","a","b","c"})
        document["animations"].push_back({{"name",name},
            {"samplers", {{{"input",1},{"output",2},{"interpolation","LINEAR"}}}},
            {"channels", {{{"sampler",0},{"target",{{"node",0},{"path","translation"}}}}}}});
    return document;
}

}
