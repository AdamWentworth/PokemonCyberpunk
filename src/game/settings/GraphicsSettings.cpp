#include "game/settings/GraphicsSettings.h"
#include "engine/core/Environment.h"
#include <atomic>
#include <fstream>
#include <memory>
#include <system_error>
#if defined(_WIN32)
#define NOMINMAX
#include <Windows.h>
#else
#include <unistd.h>
#endif

namespace cyberpunk::settings {
const std::array<GraphicsOption,14>& graphicsOptions() {
    static const std::array<GraphicsOption,14> options{{
        {"reflections","Screen reflections",&GraphicsSettings::reflections,{"Off","Low","Medium","High","Ultra"},5,false},
        {"local_shadows","Local light shadows",&GraphicsSettings::localShadows,{"Off","Low","Medium","High"},4,false},
        {"sun_shadows","Sun and moon shadows",&GraphicsSettings::sunShadows,{"Low","Medium","High","Ultra"},4,false},
        {"fog","Volumetric fog",&GraphicsSettings::fog,{"Off","Low","Medium","High","Ultra"},5,false},
        {"clouds","Volumetric clouds",&GraphicsSettings::clouds,{"Off","Medium","High","Ultra"},4,false},
        {"ambient_occlusion","Contact shading",&GraphicsSettings::ambientOcclusion,{"Off","Low","Medium","High"},4,false},
        {"indirect_lighting","Indirect light updates",&GraphicsSettings::indirectLighting,{"Low","Medium","High","Ultra"},4,false},
        {"reflection_probes","Environment reflection updates",&GraphicsSettings::reflectionProbes,{"Low","Medium","High","Ultra"},4,false},
        {"foliage","Vegetation detail",&GraphicsSettings::foliage,{"Low","Medium","High","Ultra"},4,false},
        {"geometry","Object detail",&GraphicsSettings::geometry,{"Low","Medium","High","Ultra"},4,false},
        {"particle_lighting","Rain impact lighting",&GraphicsSettings::particleLighting,{"Low","Medium","High","Ultra"},4,false},
        {"bloom","Light glow",&GraphicsSettings::bloom,{"Off","On"},2,false},
        {"texture_detail","Texture detail (restart)",&GraphicsSettings::textureDetail,{"Low","Medium","High"},3,true},
        {"filtering","Texture filtering (restart)",&GraphicsSettings::filtering,{"1x","4x","8x","16x"},4,true}
    }};
    return options;
}
GraphicsPreset parseGraphicsPreset(std::string_view name) {
    for(unsigned i=0;i<4;++i)if(engine::env::iequals(name,graphicsPresetName(GraphicsPreset(i))))
        return GraphicsPreset(i);
    throw std::invalid_argument("Graphics quality must be low, medium, high or ultra");
}
std::string_view graphicsPresetName(GraphicsPreset p) {
    constexpr std::array names{"Low","Medium","High","Ultra"};
    if(unsigned(p)>=names.size())throw std::invalid_argument("Invalid graphics preset");
    return names[unsigned(p)];
}
GraphicsSettings presetSettings(GraphicsPreset p,unsigned texture) {
    (void)graphicsPresetName(p);
    GraphicsSettings s;
    const auto q=unsigned(p);
    s.reflections=q?q+1:0;
    s.localShadows=q;s.sunShadows=q;
    s.fog=std::array<unsigned,4>{0,1,3,4}[q];
    s.clouds=q;s.ambientOcclusion=q;
    s.indirectLighting=s.reflectionProbes=s.foliage=s.geometry=s.particleLighting=q;
    s.bloom=q?1:0;s.textureDetail=texture;s.filtering=q;
    validateGraphicsSettings(s);
    return s;
}
std::string_view matchingPreset(const GraphicsSettings& s) {
    for(unsigned i=0;i<4;++i)if(s==presetSettings(GraphicsPreset(i),s.textureDetail))
        return graphicsPresetName(GraphicsPreset(i));
    return "Custom";
}
void validateGraphicsSettings(const GraphicsSettings& s) {
    for(const auto& o:graphicsOptions())if(s.*o.value>=o.count)
        throw std::invalid_argument(std::string("Invalid graphics setting: ")+o.key);
}
nlohmann::json graphicsSettingsJson(const GraphicsSettings& s) {
    validateGraphicsSettings(s);
    nlohmann::json j;
    for(const auto& o:graphicsOptions())j[o.key]=o.choices[s.*o.value];
    return j;
}
GraphicsSettings parseGraphicsSettings(const nlohmann::json& j) {
    if(!j.is_object()||j.size()!=graphicsOptions().size())
        throw std::invalid_argument("Graphics settings have missing or unknown fields");
    GraphicsSettings s;
    for(const auto& o:graphicsOptions()) {
        const auto name=j.at(o.key).get<std::string>();
        unsigned v=0;
        while(v<o.count&&!engine::env::iequals(name,o.choices[v]))++v;
        s.*o.value=v;
    }
    validateGraphicsSettings(s);return s;
}
std::filesystem::path graphicsPreferencesPath() {
    if(auto p=engine::env::get("CYBERPUNK_GRAPHICS_SETTINGS_PATH");p&&!p->empty())return *p;
#if defined(_WIN32)
    if(auto p=engine::env::get("LOCALAPPDATA");p&&!p->empty())return std::filesystem::path(*p)/"PokemonCyberpunk/settings/graphics.json";
#else
    if(auto p=engine::env::get("XDG_CONFIG_HOME");p&&!p->empty())return std::filesystem::path(*p)/"PokemonCyberpunk/graphics.json";
    if(auto p=engine::env::get("HOME");p&&!p->empty())return std::filesystem::path(*p)/".config/PokemonCyberpunk/graphics.json";
#endif
    throw std::runtime_error("Cannot locate the user graphics settings folder");
}
GraphicsPreferences::GraphicsPreferences(std::filesystem::path path,std::optional<std::string> launchPreset)
    :path_(std::move(path)) {
    try {
        if(std::filesystem::exists(path_)) {
            if(std::filesystem::file_size(path_)>65536)throw std::runtime_error("Settings file is too large");
            std::ifstream in(path_,std::ios::binary);
            if(!in)throw std::runtime_error("Cannot read graphics settings");
            const auto j=nlohmann::json::parse(in);
            if(!j.is_object()||j.size()!=2||j.at("version")!=1)throw std::runtime_error("Unsupported graphics settings version");
            active_=parseGraphicsSettings(j.at("settings"));origin_="saved";
        }
    } catch(const std::exception& e) {
        active_=presetSettings(GraphicsPreset::Medium);
        message_=std::string("Using defaults: ")+e.what();
    }
    if(launchPreset) {
        active_=presetSettings(parseGraphicsPreset(*launchPreset),active_.textureDetail);
        origin_="launch override";
    }
    requested_=active_;
}
bool GraphicsPreferences::restartRequired() const {
    for(const auto& o:graphicsOptions())if(o.restart&&active_.*o.value!=requested_.*o.value)return true;
    return false;
}
bool GraphicsPreferences::apply(const GraphicsSettings& s) {
    std::filesystem::path temporary;
    try {
        validateGraphicsSettings(s);
        if(path_.empty())throw std::runtime_error("Graphics settings path is empty");
        if(!path_.parent_path().empty())std::filesystem::create_directories(path_.parent_path());
        static std::atomic<unsigned> sequence{0};
#if defined(_WIN32)
        const auto process=GetCurrentProcessId();
#else
        const auto process=getpid();
#endif
        temporary=path_;temporary+=".tmp."+std::to_string(process)+"."+std::to_string(++sequence);
        {
            std::ofstream out(temporary,std::ios::binary|std::ios::trunc);
            out.exceptions(std::ios::badbit|std::ios::failbit);
            out<<nlohmann::json{{"version",1},{"settings",graphicsSettingsJson(s)}}.dump(2)<<'\n';
            out.close();
        }
#if defined(_WIN32)
        if(!MoveFileExW(temporary.c_str(),path_.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
            throw std::system_error(int(GetLastError()),std::system_category(),"Saving graphics settings");
#else
        std::filesystem::rename(temporary,path_);
#endif
        auto next=s;
        for(const auto& o:graphicsOptions())if(o.restart)next.*o.value=active_.*o.value;
        if(next!=active_)++revision_;
        active_=next;requested_=s;origin_="saved";message_.clear();
        return true;
    } catch(const std::exception& e) {
        std::error_code ignored;if(!temporary.empty())std::filesystem::remove(temporary,ignored);
        message_=std::string("Could not save graphics settings: ")+e.what();return false;
    }
}
nlohmann::json GraphicsPreferences::state() const {
    return {{"active",graphicsSettingsJson(active_)},{"requested",graphicsSettingsJson(requested_)},
        {"preset",matchingPreset(requested_)},{"revision",revision_},{"restart_required",restartRequired()},
        {"origin",origin_},{"message",message_}};
}
void configureGraphicsMaterialProfile(engine::render::WorldMaterialProfile& p) {
    const auto& s=graphicsSettings();p.textureMipDrop=2-s.textureDetail;
    p.maxAnisotropy=std::array<unsigned,4>{1,4,8,16}.at(s.filtering);
}
namespace { std::unique_ptr<GraphicsPreferences> preferences; }
void initializeGraphicsSettings(std::optional<std::string> commandLinePreset) {
    if(preferences)throw std::logic_error("Graphics settings already initialized");
    if(!commandLinePreset)commandLinePreset=engine::env::get("CYBERPUNK_GRAPHICS_QUALITY");
    if(!commandLinePreset)commandLinePreset=engine::env::get("CYBERPUNK_REFLECTION_QUALITY");
    preferences=std::make_unique<GraphicsPreferences>(graphicsPreferencesPath(),commandLinePreset);
}
GraphicsPreferences& graphicsPreferences() {
    if(!preferences)initializeGraphicsSettings();
    return *preferences;
}
} // namespace cyberpunk::settings
