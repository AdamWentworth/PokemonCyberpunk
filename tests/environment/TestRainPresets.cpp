#define SDL_MAIN_HANDLED
#include "game/environment/WorldEnvironment.h"
#include "game/environment/WeatherAudio.h"
#include "game/environment/WorldEnvironmentInput.h"
#include "game/environment/RainArt.h"
#include "engine/core/Environment.h"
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
void audioRoot(const std::string& path) {
#ifdef _WIN32
    CHECK(_putenv_s("PHLOSION_RAIN_AUDIO_ROOT",path.c_str())==0);
#else
    CHECK(setenv("PHLOSION_RAIN_AUDIO_ROOT",path.c_str(),1)==0);
#endif
}
int audioReview(const std::filesystem::path& root) {
    std::filesystem::create_directories(root);
    const std::array names{"light","steady","heavy"};
    const std::array minimum{.0045,.016,.026},maximum{.010,.029,.048};
    std::array<double,3> levels{};
    for (std::size_t profile=0;profile<names.size();++profile) {
        const int loopSeconds=profile==2?60:10, duration=loopSeconds+10;
        const std::size_t captureFrames=duration*48000;
        const auto path=root/(std::string(names[profile])+".wav");capturePath(path.string());
        WorldEnvironment world;world.configure("noon");world.configureWeather("overcast");world.configureRain(names[profile]);
        auto environment=world.snapshot();environment.precipitationWind={0,0};
        {
            WeatherAudio audio(false);
            for(int tick=0;tick<duration*60;++tick) audio.advance(1./60,environment,0,true,world.rainSnapshot().profile.audio);
            CHECK(audio.state()["voices"]==7 && audio.state()["sample_frames"]==captureFrames);
            CHECK(audio.state()["profile_clip_frames"][profile]==loopSeconds*48000);
        }
        capturePath("");
        std::ifstream input(path,std::ios::binary);input.seekg(44);
        std::vector<std::int16_t> samples(captureFrames*2);
        input.read(reinterpret_cast<char*>(samples.data()),static_cast<std::streamsize>(samples.size()*2));
        CHECK(input.gcount()==static_cast<std::streamsize>(samples.size()*2));
        double energy=0,steps=0,peak=0;
        for (std::size_t i=4800;i<samples.size();++i) {
            const double value=samples[i]/32768.;energy+=value*value;peak=std::max(peak,std::abs(value));
            const double difference=(samples[i]-samples[i-2])/32768.;steps+=difference*difference;
        }
        const double rms=std::sqrt(energy/(samples.size()-4800)),stepRms=std::sqrt(steps/(samples.size()-4800));
        double join=0;
        for (int channel=0;channel<2;++channel) join=std::max(join,std::abs(samples[loopSeconds*48000*2+channel]-samples[loopSeconds*48000*2+channel-2])/32768.);
        std::cout<<nlohmann::json{{"profile",names[profile]},{"rms",rms},{"peak",peak},{"join_delta",join},{"step_rms",stepRms}}.dump()<<'\n';
        CHECK(rms>minimum[profile] && rms<maximum[profile] && peak<.4 && join<6*stepRms);
        levels[profile]=rms;
    }
    CHECK(levels[1]>levels[0]*2 && levels[2]>levels[1]*1.5);
    return 0;
}
void cycleContracts(const RainPresets& presets) {
    for (const int hz : {15,30,60,144}) {
        WorldEnvironment world;world.configure("noon");world.configureWeather("cycle");world.configureRain("cycle");
        CHECK(world.rainIntensity()==0 && world.weatherCyclePosition()==0);
        CHECK(rainProfileState(world.rainSnapshot().profile)==rainProfileState(presets.at("light")));
        double previous=0,previousDensity=0,previousDetail=0,previousBody=0,previousSpray=0,previousMist=0,previousGlow=0;
        for (int tick=1;tick<=hz*180;++tick) {
            world.advance(1./hz,true);
            const double time=static_cast<double>(tick)/hz;
            const double strength=world.rainIntensity();
            CHECK(std::abs(strength-(.5-.5*std::cos(time/180*6.283185307179586)))<1e-10);
            const auto profile=world.rainSnapshot().profile;
            const double density=strength*profile.visual.densityScale;
            const double detail=std::pow(strength,profile.audio.detailExponent)*profile.audio.detailGain*profile.audio.mixGain;
            const double body=std::pow(strength,profile.audio.bodyExponent)*profile.audio.bodyGain*profile.audio.mixGain;
            const double direction=time<=90?1:-1;
            CHECK((strength-previous)*direction>=-1e-10 && std::abs(strength-previous)<.002);
            CHECK((density-previousDensity)*direction>=-1e-8);
            const double spray=strength*profile.visual.sprayOpacity;
            const double mist=strength*profile.visual.mistOpacity,glow=strength*profile.visual.glowOpacity;
            CHECK((mist-previousMist)*direction>=-1e-8 && std::abs(mist-previousMist)<.003);
            CHECK((glow-previousGlow)*direction>=-1e-8 && std::abs(glow-previousGlow)<.001);
            previousMist=mist;previousGlow=glow;
            CHECK((spray-previousSpray)*direction>=-1e-8 && std::abs(spray-previousSpray)<.001);
            CHECK((detail-previousDetail)*direction>=-1e-7 && (body-previousBody)*direction>=-1e-7);
            previous=strength;previousDensity=density;previousDetail=detail;previousBody=body;previousSpray=spray;
            if (tick==hz*45 || tick==hz*135)
                CHECK(rainProfileState(profile)==rainProfileState(presets.at("steady")));
            if (tick==hz*90) {
                CHECK(std::abs(strength-1)<1e-12);
                CHECK(rainProfileState(profile)==rainProfileState(presets.at("heavy")));
            }
        }
        CHECK(world.rainIntensity()<1e-12);
        world.advance(90,true);CHECK(std::abs(world.rainIntensity()-1)<1e-12);
        const auto paused=world.rainSnapshot();const double phase=world.weatherCyclePosition();
        world.advance(200,false);CHECK(world.weatherCyclePosition()==phase && world.rainIntensity()==1);
        CHECK(world.rainSnapshot().motion->travel==paused.motion->travel);
        CHECK(world.snapshot(.5,true).rainIntensity<1 && world.rainIntensity()==1);
        world.reset();CHECK(world.rainPreset()=="cycle" && world.weatherCyclePosition()==0 && world.rainIntensity()==0);
    }
    WorldEnvironment world;world.configure("noon");world.configureWeather("cycle");world.configureRain("cycle");
    world.advance(135,true);
    const double strength=world.rainIntensity(),cloud=world.weatherCoverage();
    world.toggleWeatherCycle();world.advance(10,true);
    CHECK(world.rainIntensity()==strength && world.weatherCoverage()==cloud);
    world.toggleWeatherCycle();CHECK(std::abs(world.rainIntensity()-strength)<1e-12);
    world.advance(1,true);CHECK(world.rainIntensity()<strength);
    const auto automatic=world.rainSnapshot();
    world.transitionRain("light");CHECK(rainProfileState(world.rainSnapshot().profile)==rainProfileState(automatic.profile));
    CHECK(world.rainSnapshot().motion->travel==automatic.motion->travel);
    world.advance(4,true);CHECK(rainProfileState(world.rainSnapshot().profile)==rainProfileState(presets.at("light")));
    world.transitionRain("cycle");CHECK(rainProfileState(world.rainSnapshot().profile)==rainProfileState(presets.at("light")));
    world.advance(4,true);CHECK(world.rainPreset()=="cycle" && !world.rainTransitioning());
    const double before=world.rainIntensity();world.transitionWeather("clear",4);
    CHECK(world.rainIntensity()==before);world.advance(2,true);CHECK(std::abs(world.rainIntensity()-before*.5)<1e-12);
    world.advance(2,true);CHECK(world.rainIntensity()==0);
    world.configureWeather("cloudy");const double fixedCloud=world.weatherCoverage();
    world.toggleWeatherCycle();CHECK(world.rainIntensity()==0 && std::abs(world.weatherCoverage()-fixedCloud)<1e-12);
    world.advance(4,true);CHECK(world.rainIntensity()>0 && !world.weatherTransitioning());
    world.advance(std::numeric_limits<double>::max(),true);
    CHECK(std::isfinite(world.rainIntensity()) && std::isfinite(world.rainSnapshot().motion->travel.y));
}
int cycleAudioReview(const std::filesystem::path& root) {
    std::filesystem::create_directories(root);
    auto samples=nlohmann::json::array();
    for (const int half : {0,1}) {
        capturePath((root/(half?"falling.wav":"rising.wav")).string());
        WorldEnvironment world;world.configure("noon");world.configureWeather("cycle");world.configureRain("cycle");
        if (half) world.advance(90,true);
        {
            WeatherAudio audio(false);
            for (int tick=0;tick<90*60;++tick) {
                world.advance(1./60,true);auto environment=world.snapshot();environment.precipitationWind={0,0};
                audio.advance(1./60,environment,0,true,world.rainSnapshot().profile.audio);
                if (tick%60==59) samples.push_back({{"seconds",half*90+(tick+1)/60},
                    {"intensity",world.rainIntensity()},{"audio",audio.state()}});
            }
            CHECK(audio.state()["voices"]==7 && audio.state()["sample_frames"]==90*48000);
        }
        capturePath("");
    }
    std::ofstream(root/"cycle-audio.json")<<samples.dump(2)<<'\n';
    std::cout<<"PASS 180-second cycle audio rendered in two 90-second halves\n";
    return 0;
}
int main(int argc,char** argv) try {
    if (argc==3 && std::string_view(argv[1])=="--audio-review") return audioReview(argv[2]);
    if (argc==3 && std::string_view(argv[1])=="--cycle-audio-review") return cycleAudioReview(argv[2]);
    const bool preparedAudio=argc==2 && std::string_view(argv[1])=="--prepared-audio";
    if(argc!=1 && !preparedAudio) return 2;
    const std::string fixtureSuffix=preparedAudio?"-prepared":"";
    const auto presets=configuredRainPresets();CHECK(presets.size()==3);
    {
        const auto previous=engine::env::get("PHLOSION_RAIN_AUDIO_ROOT").value_or("");
        const auto fixture=std::filesystem::temp_directory_path()/("cyberpunk-rain-audio-invalid"+fixtureSuffix);
        std::filesystem::create_directories(fixture);
        for (const auto& root : {fixture/"missing",fixture}) {
            if(root==fixture) std::ofstream(fixture/"light.wav")<<"invalid PCM";
            audioRoot(root.string());bool rejected=false;
            try { WeatherAudio invalid(false); } catch(const std::runtime_error&) { rejected=true; }
            audioRoot(previous);CHECK(rejected);
        }
    }
    if (preparedAudio) {
        {
            WeatherAudio audio(false);engine::render::WorldEnvironmentLighting e;
            e.enabled=true;e.rainIntensity=1;
            for (const auto* name : {"light","steady","heavy"}) {
                audio.advance(.25,e,0,true,presets.at(name).audio);
                const auto state=audio.state();
                CHECK(state["profile_gains"][2].get<float>()>0 == (std::string_view(name)=="heavy"));
                CHECK(state["voices"]==7 && state["sample_frames"]>0);
            }
            const auto frames=audio.state()["sample_frames"];
            for (int i=0;i<=100;++i) {
                const auto blend=blendRainProfiles(presets.at("steady"),presets.at("heavy"),i/100.);
                CHECK(std::abs(blend.audio.steadyWeight+blend.audio.heavyWeight-1)<1e-6);
                audio.advance(.01,e,0,true,blend.audio);
                CHECK(std::isfinite(audio.state()["peak"].get<float>()) && audio.state()["peak"]<.65);
            }
            CHECK(audio.state()["sample_frames"]>frames);
            const auto paused=audio.state()["sample_frames"];audio.advance(.5,e,0,false,presets.at("heavy").audio);
            CHECK(audio.state()["sample_frames"]==paused);
            e.rainIntensity=0;audio.advance(.1,e,0,true,presets.at("heavy").audio);
            CHECK(audio.state()["profile_gains"][2]==0 && audio.state()["peak"]==0);
            auto invalid=presets.at("heavy").audio;invalid.heavyWeight=2;
            bool rejected=false;try {audio.advance(.1,e,0,true,invalid);} catch(const std::runtime_error&) {rejected=true;}
            CHECK(rejected);
        }
    }
    CHECK(presets.at("light").visual.sprayOpacity==0 && presets.at("steady").visual.sprayOpacity>0);
    CHECK(presets.at("heavy").visual.sprayOpacity>presets.at("steady").visual.sprayOpacity);
    CHECK(presets.at("light").visual.mistOpacity==0 && presets.at("heavy").visual.mistOpacity>presets.at("steady").visual.mistOpacity);
    engine::render::RainVolume art;
    prepareRainArt(art);
    const auto invalidRoot=std::filesystem::current_path()/("rain-invalid-library-fixture"+fixtureSuffix);
    const auto invalidTexture=invalidRoot/"effects/colosseum/rain-dance/textures/attack-3.png";
    std::filesystem::create_directories(invalidTexture.parent_path());
    std::ofstream(invalidTexture)<<"invalid png";
    for (const auto& root : {invalidRoot,invalidRoot/"missing"}) {
        bool rejected=false;
        try {prepareRainArt(art,root);} catch(const std::runtime_error& error) {
            rejected=std::string(error.what()).find("PHLOSION_VFX_LIBRARY_ROOT")!=std::string::npos;
        }
        CHECK(rejected);
    }
    cycleContracts(presets);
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
    // The weather panel unified this shortcut with gameplay intensity choices.
    world.selectGameplayWeather(GameplayWeather::Clear);
    CHECK(environmentEvent(world,context,key) && world.gameplayWeather()==GameplayWeather::LightRain);
    CHECK(environmentEvent(world,context,key) && world.gameplayWeather()==GameplayWeather::MediumRain);
    CHECK(environmentEvent(world,context,key) && world.gameplayWeather()==GameplayWeather::HeavyRain);
    CHECK(environmentEvent(world,context,key) && world.gameplayWeather()==GameplayWeather::Automatic);
    context.textEditing=true;CHECK(!environmentEvent(world,context,key));
    world.reset();CHECK(world.rainPreset()=="light");
    world.transitionWeather("cloudy",0);world.advance(1,true);CHECK(world.rainIntensity()==0 && world.rainPreset()=="light");
    try { world.transitionRain("invalid");CHECK(false); } catch (const std::runtime_error& error) {
        CHECK(std::string(error.what()).find("Unknown rain preset")!=std::string::npos);
    }
    if (preparedAudio) {
        WeatherAudio audio(false);
        world.transitionWeather("overcast",0);world.transitionRain("heavy",0);
        audio.advance(1./60,world.snapshot(),0,true,world.rainSnapshot().profile.audio);
        CHECK(audio.state()["voices"]==7 && std::abs(audio.state()["wash_gain"].get<float>()-
            presets.at("heavy").audio.bodyGain*presets.at("heavy").audio.mixGain)<1e-6);
    }
    const auto temp=std::filesystem::temp_directory_path()/("cyberpunk-rain-presets-contract"+fixtureSuffix);
    std::filesystem::create_directories(temp);const auto file=temp/"presets.json";
    nlohmann::json document;
    document["schema"]="cyberpunk.rain-presets/v7";
    document["assets"]={{"streak","cyberpunk-rain-dance-streak-v1"},{"impact","cyberpunk-rain-dance-contact-v1"},
        {"mist","cyberpunk-rain-dance-mist-v1"},{"profile_audio","cyberpunk-rain-dance-audio-v1"},
        {"detail","content/audio/weather/patter.wav"},{"body","content/audio/weather/wash.wav"},{"roof","content/audio/weather/roof.wav"},{"drip","content/audio/weather/drip.wav"}};
    document["limits"]={{"drop_candidates",1215},{"impact_candidates",81},{"impact_quads",1701},
        {"spray_quads",648},{"glow_quads",81},{"mist_quads",784},{"total_contact_quads",2430},
        {"cover_queries",1345},{"draw_batches",3},{"audio_voices",11}};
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
    bad=document;bad["presets"]["light"]["audio"]["heavy_weight"]=.1;reject(bad,"profile weights");
    bad=document;bad["presets"]["heavy"]["visual"]["fall_speed"]=1;reject(bad,"wind_response");
    bad=document;bad["presets"]["light"]["visual"]["impact_lifetime"]=0;reject(bad,"impact_lifetime");
    bad=document;bad["presets"]["steady"]["visual"]["opacity"]="NaN";reject(bad,"opacity");
    bad=document;bad["presets"]["steady"]["visual"]["brightness_min"]=1;reject(bad,"brightness_min");
    bad=document;bad["presets"]["steady"]["visual"].erase("near_fade");reject(bad,"near_fade");
    bad=document;bad["limits"]["drop_candidates"]=2430;reject(bad,"drop_candidates");
    bad=document;bad["limits"]["impact_quads"]=324;reject(bad,"impact_quads");
    bad=document;bad["limits"]["spray_quads"]=82;reject(bad,"spray_quads");
    bad=document;bad["limits"]["total_contact_quads"]=244;reject(bad,"total_contact_quads");
    bad=document;bad["presets"]["heavy"]["visual"]["spray_opacity"]=.6;reject(bad,"spray_opacity");
    bad=document;bad["presets"]["heavy"]["visual"]["spray_radius"]=0;reject(bad,"spray_radius");
    bad=document;bad["presets"]["heavy"]["visual"]["mist_opacity"]=.7;reject(bad,"mist_opacity");
    bad=document;bad["presets"]["heavy"]["visual"]["glow_radius"]=1;reject(bad,"glow_radius");
    bad=document;bad["limits"]["mist_quads"]=50;reject(bad,"mist_quads");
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
    double cycleTravel=0,cycleImpacts=0;
    for (const int hz : {15,30,60,144}) {
        WorldEnvironment timed;timed.configure("noon");timed.configureWeather("cycle",417,8);timed.configureRain("cycle");
        for (int i=0;i<hz*8;++i) timed.advance(1./hz,true);
        const auto phase=timed.rainSnapshot().motion.value();
        CHECK(phase.travel.y < -176 && phase.travel.y > -240 && phase.impactSeconds>8 && phase.impactSeconds<16);
        if (hz==15) { cycleTravel=phase.travel.y;cycleImpacts=phase.impactSeconds; }
        else { CHECK(std::abs(phase.travel.y-cycleTravel)<.001 && std::abs(phase.impactSeconds-cycleImpacts)<.001); }
    }
    motion.reset();CHECK(motion.rainSnapshot().motion && motion.rainSnapshot().motion->travel==glm::dvec3{} && motion.precipitationSeconds()==0);
    configPath("");std::filesystem::remove(file);std::filesystem::remove(temp);
    if (preparedAudio) {
        const auto review=std::filesystem::temp_directory_path()/"cyberpunk-rain-profile-audio";
        audioReview(review);
        for (const auto name : {"light","steady","heavy"}) std::filesystem::remove(review/(std::string(name)+".wav"));
        std::filesystem::remove(review);
    }
    std::cout<<"PASS preset validation, steady calibration, coordinated state, interrupted transitions and continuous motion\n";
    return 0;
} catch (const std::exception& error) { std::cerr<<error.what()<<'\n';return 1; }
