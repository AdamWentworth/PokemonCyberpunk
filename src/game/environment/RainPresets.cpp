#include "game/environment/RainPresets.h"
#include "engine/core/Environment.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <stdexcept>

namespace cyberpunk::environment {
namespace {
struct AudioField { const char* name; float RainAudioSettings::*member; float minimum,maximum; };
constexpr std::array audioFields{
    AudioField{"detail_gain",&RainAudioSettings::detailGain,0,.4f},
    AudioField{"muffled_detail_gain",&RainAudioSettings::muffledDetailGain,0,.2f},
    AudioField{"body_gain",&RainAudioSettings::bodyGain,0,.3f},
    AudioField{"muffled_body_gain",&RainAudioSettings::muffledBodyGain,0,.15f},
    AudioField{"detail_exponent",&RainAudioSettings::detailExponent,.25f,4},
    AudioField{"body_exponent",&RainAudioSettings::bodyExponent,.25f,4},
    AudioField{"shelter_seconds",&RainAudioSettings::shelterSeconds,.05f,5},
    AudioField{"wind_scale",&RainAudioSettings::windScale,0,2},
    AudioField{"mix_gain",&RainAudioSettings::mixGain,.25f,6},
    AudioField{"roof_gain",&RainAudioSettings::roofGain,0,.5f},
    AudioField{"drip_gain",&RainAudioSettings::dripGain,0,.5f},
    AudioField{"light_weight",&RainAudioSettings::lightWeight,0,1},
    AudioField{"steady_weight",&RainAudioSettings::steadyWeight,0,1},
    AudioField{"heavy_weight",&RainAudioSettings::heavyWeight,0,1}
};
float number(const nlohmann::json& object,std::string_view name,float minimum,float maximum) {
    const auto& value=object.at(std::string(name));
    if (!value.is_number()) throw std::runtime_error(std::string(name)+": expected a number");
    const double n=value.get<double>();
    if (!std::isfinite(n)||std::abs(n)>std::numeric_limits<float>::max())
        throw std::runtime_error(std::string(name)+": out of range");
    const float value32=static_cast<float>(n);
    if (!std::isfinite(value32)||value32<minimum||value32>maximum)
        throw std::runtime_error(std::string(name)+": out of range");
    return value32;
}
void keys(const nlohmann::json& object,const std::vector<std::string>& expected) {
    if (!object.is_object()) throw std::runtime_error("expected an object");
    for (auto it=object.begin();it!=object.end();++it)
        if (std::find(expected.begin(),expected.end(),it.key())==expected.end())
            throw std::runtime_error(it.key()+": unknown field");
    for (const auto& key : expected) if (!object.contains(key)) throw std::runtime_error(key+": missing field");
}
}
RainPresets loadRainPresets(const std::filesystem::path& path) {
    std::string context="document";
    try {
        std::ifstream input(path);
        if (!input) throw std::runtime_error("cannot open file");
        const auto document=nlohmann::json::parse(input);
        keys(document,{"schema","assets","limits","presets"});
        if (document.at("schema")!="cyberpunk.rain-presets/v7") throw std::runtime_error("schema: expected cyberpunk.rain-presets/v7 (source audio profile weights required)");
        context="assets";
        const auto& assets=document.at("assets");
        keys(assets,{"streak","impact","mist","detail","body","roof","drip","profile_audio"});
        if (assets.at("profile_audio")!="cyberpunk-rain-dance-audio-v1") throw std::runtime_error("profile_audio: unsupported asset");
        for (const auto& [key,expected] : std::array{
            std::pair{"streak","cyberpunk-rain-dance-streak-v1"},std::pair{"impact","cyberpunk-rain-dance-contact-v1"},
            std::pair{"mist","cyberpunk-rain-dance-mist-v1"},std::pair{"detail","content/audio/weather/patter.wav"},std::pair{"body","content/audio/weather/wash.wav"},
            std::pair{"roof","content/audio/weather/roof.wav"},std::pair{"drip","content/audio/weather/drip.wav"}}) {
            if (assets.at(key)!=expected) throw std::runtime_error(std::string(key)+": unsupported rain asset");
            if ((std::string_view(key)!="streak"&&std::string_view(key)!="impact"&&std::string_view(key)!="mist") &&
                !std::filesystem::is_regular_file(std::filesystem::path(engine::env::get("PHLOSION_BATTLE_POKEMON_ROOT").value_or(CYBERPUNK_PROJECT_ROOT))/expected))
                throw std::runtime_error(std::string(key)+": recording does not exist");
        }
        context="limits";
        const auto& limits=document.at("limits");
        keys(limits,{"drop_candidates","impact_candidates","impact_quads","spray_quads","glow_quads","mist_quads","total_contact_quads","cover_queries","draw_batches","audio_voices"});
        for (const auto& [key,expected] : std::array{std::pair{"drop_candidates",1215},std::pair{"impact_candidates",81},
            std::pair{"impact_quads",1701},std::pair{"spray_quads",648},std::pair{"glow_quads",81},std::pair{"mist_quads",784},std::pair{"total_contact_quads",2430},
            std::pair{"cover_queries",1345},std::pair{"draw_batches",3},std::pair{"audio_voices",11}})
            if (!limits.at(key).is_number_integer()||limits.at(key)!=expected)
                throw std::runtime_error(std::string(key)+": must equal the declared aggregate cap");
        context="presets";const auto& profiles=document.at("presets");
        keys(profiles,{"light","steady","heavy"});
        RainPresets result;
        for (auto it=profiles.begin();it!=profiles.end();++it) {
            context=it.key();keys(it.value(),{"visual","audio","surfaces","layers"});RainProfile profile;
            context=it.key()+"/visual";
            std::vector<std::string> names;
            for (const auto& field : engine::render::rainSettingFields) names.emplace_back(field.name);
            const auto& visual=it.value().at("visual");keys(visual,names);
            for (const auto& field : engine::render::rainSettingFields)
                profile.visual.*field.member=number(visual,field.name,field.minimum,field.maximum);
            if (const auto invalid=engine::render::invalidRainSetting(profile.visual);!invalid.empty())
                throw std::runtime_error(std::string(invalid)+": inconsistent range");
            if (profile.visual.densityScale>1) throw std::runtime_error("density_scale: exceeds the shared candidate population");
            context=it.key()+"/audio";const auto& audio=it.value().at("audio");names.clear();
            for (const auto& field : audioFields) names.emplace_back(field.name);
            keys(audio,names);
            for (const auto& field : audioFields)
                profile.audio.*field.member=number(audio,field.name,field.minimum,field.maximum);
            if (profile.audio.lightWeight!=(it.key()=="light"?1.f:0.f) ||
                profile.audio.steadyWeight!=(it.key()=="steady"?1.f:0.f) ||
                profile.audio.heavyWeight!=(it.key()=="heavy"?1.f:0.f))
                throw std::runtime_error("profile weights: expected the matching source endpoint");
            context=it.key()+"/surfaces";const auto& surfaces=it.value().at("surfaces");
            keys(surfaces,{"wetting_scale","puddle_scale"});
            profile.wettingScale=number(surfaces,"wetting_scale",0,2);
            profile.puddleScale=number(surfaces,"puddle_scale",0,2);
            context=it.key()+"/layers";const auto& layers=it.value().at("layers");
            keys(layers,{"near","middle","far"});profile.layers.emplace();
            const std::array bandNames{"near","middle","far"};
            for (std::size_t band=0;band<3;++band) {
                context=it.key()+"/layers/"+bandNames[band];names.clear();
                for (const auto& field : engine::render::rainBandFields) names.emplace_back(field.name);
                const auto& values=layers.at(bandNames[band]);keys(values,names);
                auto& settings=profile.layers->bands[band];
                for (const auto& field : engine::render::rainBandFields)
                    settings.*field.member=number(values,field.name,field.minimum,field.maximum);
                if (const auto invalid=engine::render::invalidRainBand(settings,band);!invalid.empty())
                    throw std::runtime_error(std::string(invalid)+": inconsistent rain band");
            }
            result.emplace(it.key(),profile);
        }
        for (const auto& [name,profile] : result) for (std::size_t band=0;band<3;++band) {
            if (profile.layers->bands[band].speed!=result.at("steady").layers->bands[band].speed ||
                profile.layers->bands[band].cellSize!=result.at("steady").layers->bands[band].cellSize) {
                context=name+"/layers";
                throw std::runtime_error("speed/cell_size: band motion grid must match steady for continuous transitions");
            }
        }
        return result;
    } catch (const std::exception& error) {
        throw std::runtime_error(path.string()+" ["+context+"]: "+error.what());
    }
}
RainPresets configuredRainPresets() {
    const auto root=std::filesystem::path(engine::env::get("PHLOSION_BATTLE_POKEMON_ROOT").value_or(CYBERPUNK_PROJECT_ROOT));
    auto path=std::filesystem::path(engine::env::get("PHLOSION_RAIN_PRESETS_PATH").value_or("config/environment/rain_presets.json"));
    if (path.is_relative()) path=root/path;
    return loadRainPresets(path);
}
RainProfile blendRainProfiles(const RainProfile& a,const RainProfile& b,double weight) {
    if (weight<=1e-12) return a;
    if (weight>=1-1e-12) return b;
    RainProfile result;const float t=static_cast<float>(std::clamp(weight,0.,1.));
    const auto blend=[t](float x,float y) { return t==0?x:t==1?y:x+(y-x)*t; };
    for (const auto& field : engine::render::rainSettingFields)
        result.visual.*field.member=blend(a.visual.*field.member,b.visual.*field.member);
    for (const auto& field : audioFields)
        result.audio.*field.member=blend(a.audio.*field.member,b.audio.*field.member);
    result.wettingScale=blend(a.wettingScale,b.wettingScale);result.puddleScale=blend(a.puddleScale,b.puddleScale);
    if (a.layers.has_value()!=b.layers.has_value()) throw std::runtime_error("Cannot blend different rain layer contracts");
    if (a.layers) {
        result.layers.emplace();
        for (std::size_t band=0;band<3;++band) for (const auto& field : engine::render::rainBandFields)
            result.layers->bands[band].*field.member=blend(a.layers->bands[band].*field.member,b.layers->bands[band].*field.member);
    }
    return result;
}
nlohmann::json rainProfileState(const RainProfile& p) {
    nlohmann::json result;
    for (const auto& field : engine::render::rainSettingFields) result["visual"][field.name]=p.visual.*field.member;
    for (const auto& field : audioFields) result["audio"][field.name]=p.audio.*field.member;
    if (p.layers) {
        const std::array bandNames{"near","middle","far"};
        for (std::size_t band=0;band<3;++band) for (const auto& field : engine::render::rainBandFields)
            result["layers"][bandNames[band]][field.name]=p.layers->bands[band].*field.member;
    }
    result["surfaces"]={{"wetting_scale",p.wettingScale},{"puddle_scale",p.puddleScale}};
    return result;
}
} // namespace cyberpunk::environment
