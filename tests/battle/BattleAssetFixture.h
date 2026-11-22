#pragma once

#include <nlohmann/json.hpp>
#include <array>
#include <bit>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace cyberpunk::battle::test {
namespace fs = std::filesystem;
// The coordinator validates the complete wet-surface package even for a dry scene.
inline void writeDryWetSurfacePackage(const fs::path& project) {
    const auto root=project/".phlosion/wet-surfaces/v1";
    fs::create_directories(root);
    auto masks=nlohmann::json::array();
    for (const auto& [name, width] : std::array{
            std::pair{"raindrops_mask.rgba",512},std::pair{"rainleaks_mask.rgba",1024},
            std::pair{"rainripples_mask.rgba",1024}}) {
        std::size_t bytes=0;
        int levels=0;
        for (int size=width;size>0;size/=2,++levels) bytes+=4*std::size_t(size)*size;
        const std::vector<char> dry(bytes,0);
        std::ofstream mask(root/name,std::ios::binary);
        mask.write(dry.data(),static_cast<std::streamsize>(dry.size()));
        if(!mask.good()) throw std::runtime_error("Could not write dry test mask");
        std::uint64_t hash=14695981039346656037ull;
        for (std::size_t i=0;i<bytes;++i) hash*=1099511628211ull;
        std::ostringstream digest;
        digest<<std::hex<<std::setfill('0')<<std::setw(16)<<hash;
        masks.push_back({{"file",name},{"width",width},{"height",width},{"levels",levels},
            {"bytes",bytes},{"fnv64",digest.str()}});
    }
    std::ofstream manifest(root/"wet.json");
    manifest<<nlohmann::json{{"schema","cyberpunk.wet-surfaces/v1"},
        {"sampling","linear-rgba8-repeat"},{"masks",masks}}.dump();
    if(!manifest.good()) throw std::runtime_error("Could not write dry test surface manifest");
}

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
