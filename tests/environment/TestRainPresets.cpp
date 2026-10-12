#define SDL_MAIN_HANDLED
#include "game/environment/WorldEnvironment.h"
#include "game/environment/WeatherAudio.h"
#include "game/environment/WorldEnvironmentInput.h"
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>
#include <cstdint>
#include <stdexcept>

using namespace cyberpunk::environment;
#define CHECK(x) do { if (!(x)) throw std::runtime_error(std::to_string(__LINE__)+": " #x); } while(false)
void configPath(const std::string& path) {
#ifdef _WIN32
    CHECK(_putenv_s("PHLOSION_RAIN_PRESETS_PATH",path.c_str())==0);
#else
    CHECK(setenv("PHLOSION_RAIN_PRESETS_PATH",path.c_str(),1)==0);
#endif
}
void capturePath(const std::string& path) {
#ifdef _WIN32
    CHECK(_putenv_s("PHLOSION_WEATHER_AUDIO_CAPTURE",path.c_str())==0);
#else
    CHECK(setenv("PHLOSION_WEATHER_AUDIO_CAPTURE",path.c_str(),1)==0);
#endif
}
int audioReview(const std::filesystem::path& root) {
    std::filesystem::create_directories(root);
    const std::array names{"light","steady","heavy"};
    const std::array minimum{.0045,.016,.026},maximum{.010,.029,.048};
    std::array<double,3> levels{};
    for (std::size_t profile=0;profile<names.size();++profile) {
        const auto path=root/(std::string(names[profile])+".wav");capturePath(path.string());
        WorldEnvironment world;world.configure("noon");world.configureWeather("overcast");world.configureRain(names[profile]);
        auto environment=world.snapshot();environment.precipitationWind={0,0};
        {
            WeatherAudio audio(false);
            for(int tick=0;tick<1200;++tick) audio.advance(1./60,environment,0,true,world.rainSnapshot().profile.audio);
            CHECK(audio.state()["voices"]==5 && audio.state()["sample_frames"]==960000);
        }
        capturePath("");
        std::ifstream input(path,std::ios::binary);input.seekg(44);
        std::vector<std::int16_t> samples(960000*2);
        input.read(reinterpret_cast<char*>(samples.data()),static_cast<std::streamsize>(samples.size()*2));
        CHECK(input.gcount()==static_cast<std::streamsize>(samples.size()*2));
        double energy=0,steps=0,peak=0;
        for (std::size_t i=4800;i<samples.size();++i) {
            const double value=samples[i]/32768.;energy+=value*value;peak=std::max(peak,std::abs(value));
            const double difference=(samples[i]-samples[i-2])/32768.;steps+=difference*difference;
        }
        const double rms=std::sqrt(energy/(samples.size()-4800)),stepRms=std::sqrt(steps/(samples.size()-4800));
        double join=0;
        for (int channel=0;channel<2;++channel) join=std::max(join,std::abs(samples[480000*2+channel]-samples[480000*2+channel-2])/32768.);
        std::cout<<nlohmann::json{{"profile",names[profile]},{"rms",rms},{"peak",peak},{"join_delta",join},{"step_rms",stepRms}}.dump()<<'\n';
        CHECK(rms>minimum[profile] && rms<maximum[profile] && peak<.4 && join<6*stepRms);
        levels[profile]=rms;
    }
    CHECK(levels[1]>levels[0]*2 && levels[2]>levels[1]*1.5);
    return 0;
}
int main(int argc,char** argv) try {
    if (argc==3 && std::string_view(argv[1])=="--audio-review") return audioReview(argv[2]);
    const auto presets=configuredRainPresets();CHECK(presets.size()==3);
    const auto defaults=rainProfileState(presets.at("steady"));
    CHECK(presets.at("steady").layers && presets.at("heavy").layers);
    CHECK(presets.at("steady").visual.densityScale<.7f && presets.at("heavy").visual.densityScale==1);
    CHECK(presets.at("heavy").audio.mixGain>presets.at("steady").audio.mixGain);
    CHECK(presets.at("light").visual.densityScale<presets.at("steady").visual.densityScale);
    CHECK(presets.at("heavy").audio.bodyGain>presets.at("steady").audio.bodyGain);
    WorldEnvironment world;world.configure("noon");world.configureWeather("overcast");
    world.configureRain("light");world.advance(12,true);
    CHECK(world.rainPreset()=="light" && world.rainIntensity()==1);
    world.transitionRain("heavy",4);world.advance(2,true);
    CHECK(world.rainTransitioning());
    const auto midpoint=world.rainSnapshot();
    const auto generation=midpoint.motion->generation;
    const auto expected=blendRainProfiles(presets.at("light"),presets.at("heavy"),.5);
    CHECK(rainProfileState(midpoint.profile)==rainProfileState(expected));
    world.transitionRain("steady",4);
    CHECK(rainProfileState(world.rainSnapshot().profile)==rainProfileState(midpoint.profile));
    const auto frozen=rainProfileState(world.rainSnapshot().profile);world.advance(100,false);
    CHECK(rainProfileState(world.rainSnapshot().profile)==frozen);
    CHECK(world.rainSnapshot().motion->generation==generation);
    CHECK(rainProfileState(world.rainSnapshot(.25,true).profile)!=frozen);
    CHECK(rainProfileState(world.rainSnapshot().profile)==frozen);
    world.advance(4,true);CHECK(!world.rainTransitioning());CHECK(rainProfileState(world.rainSnapshot().profile)==defaults);
    world.reset();CHECK(world.rainPreset()=="light" && world.precipitationSeconds()==0);
    CHECK(world.rainSnapshot().motion->generation>generation);
    WorldEnvironment wrapping;wrapping.configure("noon");wrapping.configureWeather("overcast");
    const auto wrapGeneration=wrapping.rainSnapshot().motion->generation;
    wrapping.advance(8191.99,true);
    CHECK(wrapping.rainSnapshot().motion->generation==wrapGeneration);
    CHECK(wrapping.rainSnapshot(.02,true).motion->generation>wrapGeneration);
    CHECK(wrapping.rainSnapshot().motion->generation==wrapGeneration);
    wrapping.advance(.02,true);
    CHECK(wrapping.rainSnapshot().motion->generation>wrapGeneration);
    engine::editor::EditorSdlGameInputContext context;
    context.windowId=7;context.windowFocused=true;context.activeGameViewport=true;context.viewportFocused=true;
    SDL_Event key{};key.type=SDL_KEYDOWN;key.key.windowID=7;key.key.keysym.sym=SDLK_DELETE;
    CHECK(!environmentEvent(world,context,key));key.key.keysym.mod=KMOD_LCTRL;
    CHECK(environmentEvent(world,context,key) && world.rainPreset()=="steady");
    context.textEditing=true;CHECK(!environmentEvent(world,context,key));
    world.reset();CHECK(world.rainPreset()=="light");
    world.transitionWeather("cloudy",0);world.advance(1,true);CHECK(world.rainIntensity()==0 && world.rainPreset()=="light");
    try { world.transitionRain("invalid");CHECK(false); } catch (const std::runtime_error& error) {
        CHECK(std::string(error.what()).find("Unknown rain preset")!=std::string::npos);
    }
    WeatherAudio audio(false);
    world.transitionWeather("overcast",0);world.transitionRain("heavy",0);
    audio.advance(1./60,world.snapshot(),0,true,world.rainSnapshot().profile.audio);
    CHECK(audio.state()["voices"]==5 && std::abs(audio.state()["wash_gain"].get<float>()-
        presets.at("heavy").audio.bodyGain*presets.at("heavy").audio.mixGain)<1e-6);
    const auto temp=std::filesystem::temp_directory_path()/"cyberpunk-rain-presets-contract";
    std::filesystem::create_directories(temp);const auto file=temp/"presets.json";
    nlohmann::json document;
    document["schema"]="cyberpunk.rain-presets/v4";
    document["assets"]={{"streak","cyberpunk-rain-streak-atlas-v2"},{"impact","cyberpunk-rain-impact-atlas-v3"},
        {"detail","content/audio/weather/patter.wav"},{"body","content/audio/weather/wash.wav"},{"roof","content/audio/weather/roof.wav"},{"drip","content/audio/weather/drip.wav"}};
    document["limits"]={{"drop_candidates",1215},{"impact_candidates",81},{"impact_quads",162},{"cover_queries",1296},{"draw_batches",2},{"audio_voices",9}};
    for (const auto& [name,profile] : presets) document["presets"][name]=rainProfileState(profile);
    const auto write=[&](const nlohmann::json& data) {std::ofstream out(file);out<<data.dump();};
    write(document);CHECK(loadRainPresets(file).size()==3);
    auto boundary=document;boundary["presets"]["light"]["visual"]["length"]=.01;
    write(boundary);CHECK(loadRainPresets(file).at("light").visual.length==.01f);
    const auto reject=[&](nlohmann::json data,const std::string& field) {
        write(data);
        try { loadRainPresets(file);CHECK(false); } catch (const std::exception& error) {
            CHECK(std::string(error.what()).find(file.string())!=std::string::npos);
            CHECK(std::string(error.what()).find(field)!=std::string::npos);
        }
    };
    auto bad=document;bad["presets"]["heavy"]["visual"]["fall_speed"]=-1;reject(bad,"heavy/visual");
    bad=document;bad["presets"]["heavy"]["visual"]["fall_speed"]=1;reject(bad,"wind_response");
    bad=document;bad["presets"]["light"]["visual"]["impact_lifetime"]=0;reject(bad,"impact_lifetime");
    bad=document;bad["presets"]["steady"]["visual"]["opacity"]="NaN";reject(bad,"opacity");
    bad=document;bad["presets"]["steady"]["visual"]["brightness_min"]=1;reject(bad,"brightness_min");
    bad=document;bad["presets"]["steady"]["visual"].erase("near_fade");reject(bad,"near_fade");
    bad=document;bad["limits"]["drop_candidates"]=2430;reject(bad,"drop_candidates");
    bad=document;bad["limits"]["impact_quads"]=324;reject(bad,"impact_quads");
    bad=document;bad["schema"]="cyberpunk.rain-presets/v2";reject(bad,"schema");
    bad=document;bad["assets"]["detail"]="../missing.wav";reject(bad,"detail");
    bad=document;bad["schema"]="v2";reject(bad,"schema");
    bad=document;bad["presets"]["heavy"]["audio"]["shelter_seconds"]=0;reject(bad,"shelter_seconds");
    bad=document;bad["presets"]["heavy"]["audio"]["mix_gain"]=7;reject(bad,"mix_gain");
    bad=document;bad["presets"]["heavy"]["layers"]["near"]["far_distance"]=32;reject(bad,"far_distance");
    bad=document;bad["presets"]["heavy"]["layers"]["near"]["speed"]=.8;reject(bad,"speed");
    bad=document;bad["presets"]["heavy"]["layers"]["near"]["speed"]=1;reject(bad,"speed");
    bad=document;bad["presets"]["heavy"]["visual"]["density_scale"]=1.25;reject(bad,"density_scale");
    // A custom speed/rate must change phase continuously, including interrupted transitions.
    document["presets"]["heavy"]["visual"]["fall_speed"]=30;
    document["presets"]["heavy"]["visual"]["impact_rate_scale"]=2;
    write(document);configPath(file.string());
    WorldEnvironment motion;motion.configure("noon");motion.configureWeather("overcast");motion.advance(12,true);
    motion.transitionRain("heavy",4);
    auto phase=motion.rainSnapshot();CHECK(phase.motion && phase.motion->travel.y==-264);
    motion.advance(2,true);phase=motion.rainSnapshot();
    CHECK(std::abs(phase.motion->travel.y+311)<1e-5 && std::abs(phase.motion->impactSeconds-14.375)<1e-5);
    motion.transitionRain("steady",2);CHECK(motion.rainSnapshot().motion->travel.y==phase.motion->travel.y);
    const auto atRest=motion.rainSnapshot();motion.advance(100,false);
    CHECK(motion.rainSnapshot().motion->travel==atRest.motion->travel);
    CHECK(motion.rainSnapshot(.01,true).motion->travel.y<atRest.motion->travel.y);
    double reference=0;
    for (const int hz : {15,30,60,144}) {
        WorldEnvironment timed;timed.configure("noon");timed.configureWeather("overcast");timed.transitionRain("heavy",4);
        for (int i=0;i<hz*6;++i) timed.advance(1./hz,true);
        const auto value=timed.rainSnapshot();CHECK(!timed.rainTransitioning());
        CHECK(std::abs(value.motion->travel.y+164)<.0001);
        if (hz==15) reference=timed.surfaceWetness();else CHECK(std::abs(timed.surfaceWetness()-reference)<.0002);
    }
    motion.reset();CHECK(motion.rainSnapshot().motion && motion.rainSnapshot().motion->travel==glm::dvec3{} && motion.precipitationSeconds()==0);
    configPath("");std::filesystem::remove(file);std::filesystem::remove(temp);
    const auto review=std::filesystem::temp_directory_path()/"cyberpunk-rain-profile-audio";
    audioReview(review);
    for (const auto name : {"light","steady","heavy"}) std::filesystem::remove(review/(std::string(name)+".wav"));
    std::filesystem::remove(review);
    std::cout<<"PASS preset validation, steady calibration, coordinated state, interrupted transitions and continuous motion\n";
    return 0;
} catch (const std::exception& error) { std::cerr<<error.what()<<'\n';return 1; }
