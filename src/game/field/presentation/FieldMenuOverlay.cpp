#include "game/field/presentation/FieldMenuOverlay.h"
#include "game/field/presentation/FieldSummaryModel.h"
#include "game/presentation/ColosseumMessagePanel.h"
#include "engine/core/Environment.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace cyberpunk::field::presentation {
namespace {
using json = nlohmann::json;
using Color = std::array<float, 4>;
constexpr Color white{1,1,1,1}, green{.12f,1,0,1}, dark{.12f,.32f,.37f,1};
struct Assets {
    std::filesystem::path root;
    json data, font, condensed, device, cursor;
    std::string fontPath, condensedPath;
    mutable json messageFont;
    mutable std::string messageFontPath;
    mutable json worldMap;
    mutable std::string choicePath;
    explicit Assets(const std::string& path) : root(path) {
        std::ifstream f(root / "field_ui.json"), g(root / "font/manifest.json");
        if (!(f >> data) || !(g >> font) || data.at("schema") != "cyberpunk-field-ui-v1" ||
            data.at("source_sha1") != "870e8b9693ca780782d80f22a6a4572d8ba9458f" ||
            font.at("source_sha1") != data.at("source_sha1") || font.at("font_id") != 1)
            throw std::runtime_error("Invalid recovered field-menu assets: " + path);
        for (const auto& entry : data.at("textures")) {
            const std::filesystem::path name(entry.at("file").get<std::string>());
            if (name != name.filename() || !std::filesystem::is_regular_file(root / name))
                throw std::runtime_error("Missing field-menu texture");
        }
        fontPath = (root / "font/font1_ascii.png").generic_string();
        std::ifstream narrow(root / "font3/manifest.json");
        if (!(narrow >> condensed) || condensed.at("font_id") != 3 ||
            condensed.at("source_sha1") != data.at("source_sha1"))
            throw std::runtime_error("Invalid recovered summary font");
        condensedPath = (root / "font3/font3_ascii.png").generic_string();
        std::ifstream clip(root / "device/manifest.json");
        if (!(clip >> device) || device.at("schema") != "cyberpunk-pda-device-v1" ||
            device.at("source_sha256") != "f8e50ad88a0e20d7bdb3a7d67eb5adc4cda3f8fed745234922e9d8d6c5ae366b" ||
            device.at("fps") != 30 || device.at("frames").size() != 30 || device.at("atlases").size() != 3)
            throw std::runtime_error("Invalid recovered PDA device animation");
        for (const auto& atlas : device.at("atlases")) {
            const std::filesystem::path file(atlas.at("file").get<std::string>());
            if (file != file.filename() || !std::filesystem::is_regular_file(root / "device" / file))
                throw std::runtime_error("Missing PDA device atlas");
        }
        std::ifstream rings(root / "cursor/manifest.json");
        if (!(rings >> cursor) || cursor.at("schema") != "cyberpunk-pda-cursor-v1" ||
            cursor.at("source_sha1") != data.at("source_sha1") || cursor.at("frames") != 720 ||
            cursor.at("cell") != 48 || cursor.at("columns") != 36 || cursor.at("rings").size() != 3)
            throw std::runtime_error("Invalid recovered PDA cursor");
        constexpr std::array<float,3> periods{14,-12,10};
        for (int i=0;i<3;++i) {
            const auto& ring=cursor.at("rings")[i];
            const std::filesystem::path file(ring.at("file").get<std::string>());
            if (file!=file.filename() || !std::filesystem::is_regular_file(root/"cursor"/file) ||
                ring.at("period")!=periods[i] || ring.at("size")!=json::array({1728,960}))
                throw std::runtime_error("Invalid PDA cursor atlas");
        }
    }
    void loadChoice() const {
        if (!choicePath.empty()) return;
        json manifest;
        std::ifstream source(root / "choice/manifest.json");
        if (!(source >> manifest) || manifest.at("schema") != "cyberpunk-field-choice-v1" ||
            manifest.at("source_sha1") != data.at("source_sha1") ||
            manifest.at("texture_sha256") != "a6b3f6ca5360367c8ffede8e14a97c549485b451f5e89ecf47926e867f3e7906" ||
            manifest.at("file") != "choice.png" || manifest.at("size") != json{186,87} ||
            !std::filesystem::is_regular_file(root / "choice/choice.png"))
            throw std::runtime_error("Missing recovered field choice UI; see docs/OUTSKIRT_INTERIOR.md");
        choicePath = (root / "choice/choice.png").generic_string();
    }
    void loadMessageFont() const {
        if (!messageFontPath.empty()) return;
        std::ifstream message(root / "font0/manifest.json");
        if (!(message >> messageFont) || messageFont.at("font_id") != 0 ||
            messageFont.at("source_sha1") != data.at("source_sha1") ||
            !messageFont.at("glyphs").contains("8241"))
            throw std::runtime_error("Missing recovered story message font/speaker glyph");
        messageFontPath = (root / "font0/font0_ascii.png").generic_string();
    }
    void loadWorldMap() const {
        if (!worldMap.is_null()) return;
        json manifest;
        std::ifstream source(root / "world-map/manifest.json");
        if (!(source >> manifest) || manifest.at("schema") != "cyberpunk-world-map-v2" ||
            manifest.at("source_sha1") != data.at("source_sha1") || manifest.at("menu") != 0xbd ||
            manifest.at("source_sha256") != "199a6284bc7f7f4eb53855f88ba7058d195dd4c3af23d38c2fc55cd0290315ee")
            throw std::runtime_error("Missing recovered world map; see docs/WORLD_MAP.md");
        for (const auto* name : {"menu_039", "menu_038", "mapsnap000"}) {
            const auto file = manifest.at("textures").at(name).at("file").get<std::string>();
            const json size = std::string(name) == "menu_039" ? json{640,480} :
                              std::string(name) == "menu_038" ? json{94,114} : json{134,100};
            if (std::filesystem::path(file).filename() != file ||
                manifest["textures"][name]["size"] != size ||
                !std::filesystem::is_regular_file(root / "world-map" / file))
                throw std::runtime_error("Invalid recovered world-map texture");
        }
        worldMap = std::move(manifest);
    }
};
struct Canvas {
    IRenderBackend& renderer;
    const Assets& a;
    int width, height;
    float scale, ox, oy, alpha = 1;
    float clipLeft = -100000, clipRight = 100000;
    std::vector<IRenderBackend::DebugSprite> sprites;
    Canvas(IRenderBackend& r, const Assets& assets, int w, int h, bool root)
        : renderer(r), a(assets), width(w), height(h),
          scale(std::min(w / 640.0f, h / 480.0f)),
          ox(root ? w - 640 * scale : (w - 640 * scale) / 2), oy((h - 480 * scale) / 2) {}
    void flush() {
        if (!sprites.empty()) renderer.drawDebugSprites(sprites.data(),sprites.size(),width,height);
        sprites.clear();
    }
    void box(float x,float y,float w,float h,Color c) {
        flush();
        IRenderBackend::DebugQuad q{ox+x*scale,oy+y*scale,w*scale,h*scale,c[0],c[1],c[2],c[3]*alpha};
        renderer.drawDebugQuads(&q,1,width,height);
    }
    void sprite(const std::string& path,float tw,float th,float x,float y,float w,float h,
                float u,float v,float uw,float vh,Color c=white) {
        float u0 = w < 0 ? u+uw : u, u1 = w < 0 ? u : u+uw;
        const float v0 = h < 0 ? v+vh : v, v1 = h < 0 ? v : v+vh;
        const bool mirrored = w < 0;
        w = std::abs(w);
        const float left = std::max(x,clipLeft), right = std::min(x+w,clipRight);
        if (right <= left || w <= 0) return;
        const float span = u1-u0, start = u0;
        u0 = start+span*(left-x)/w; u1 = start+span*(right-x)/w;
        x=left; w=right-left;
        sprites.push_back({ox+x*scale,oy+y*scale,w*scale,std::abs(h)*scale,
            (u0+(mirrored?-.5f:.5f))/tw,(v0+(h<0?-.5f:.5f))/th,(u1+(mirrored?.5f:-.5f))/tw,(v1+(h<0?.5f:-.5f))/th,c[0],c[1],c[2],c[3]*alpha,path});
    }
    void art(const std::string& id,float x,float y,float w,float h,float u,float v,float uw,float vh,Color c=white) {
        const auto& t=a.data.at("textures").at(id);
        sprite((a.root/t.at("file").get<std::string>()).generic_string(),t["size"][0],t["size"][1],x,y,w,h,u,v,uw,vh,c);
    }
    void strip(const std::string& id,float x,float y,float w,float h,
               float u,float v,float sw,float sh,float left,float right) {
        art(id,x,y,left,h,u,v,left,sh);
        art(id,x+left,y,w-left-right,h,u+left,v,sw-left-right,sh);
        art(id,x+w-right,y,right,h,u+sw-right,v,right,sh);
    }
    void record(int menu,int id,float dx=0,float dy=0,Color color=white) {
        for (const auto& e:a.data.at("menus").at(std::to_string(menu)).at("sprites")) if(e.at("id")==id) {
            art(e.at("texture"),e["xy"][0].get<float>()+dx,e["xy"][1].get<float>()+dy,
                e["size"][0],e["size"][1],e["crop"][0],e["crop"][1],e["crop"][2],e["crop"][3],color); return;
        }
        throw std::runtime_error("Missing field-menu layout record");
    }
    void menu(int id) { for(const auto& e:a.data.at("menus").at(std::to_string(id)).at("sprites")) record(id,e.at("id")); }
    float textWidth(const std::string& value,float size=1,bool narrow=false) const {
        float result=0;
        for(std::size_t i=0;i<value.size();) {
            unsigned int cp=static_cast<unsigned char>(value[i++]);
            if(cp>=0xc0 && cp<0xe0 && i<value.size()) cp=((cp&31)<<6)|(static_cast<unsigned char>(value[i++])&63);
            else if(cp>=0xe0 && i+1<value.size()) {
                const auto b=static_cast<unsigned char>(value[i++]);
                cp=((cp&15)<<12)|((b&63)<<6)|(static_cast<unsigned char>(value[i++])&63);
            }
            if(cp=='*') { result+=15*size; continue; }
            const auto& glyphs=(narrow?a.condensed:a.font).at("glyphs");
            const auto it=glyphs.find(std::to_string(cp));
            if(it!=glyphs.end()) result+=it->at("advance").get<float>()*size;
        }
        return result;
    }
    void text(const std::string& value,float x,float y,Color c=white,float size=1,bool narrow=false,bool message=false,float spaceAdvance=0) {
        const float start=x;
        for (std::size_t i=0;i<value.size();) {
            unsigned int cp=static_cast<unsigned char>(value[i++]);
            if (cp>=0xc0 && cp<0xe0 && i<value.size()) cp=((cp&31)<<6)|(static_cast<unsigned char>(value[i++])&63);
            else if (cp>=0xe0 && i+1<value.size()) {
                const auto b=static_cast<unsigned char>(value[i++]);
                cp=((cp&15)<<12)|((b&63)<<6)|(static_cast<unsigned char>(value[i++])&63);
            }
            if (cp=='\n') { x=start; y+=(message?33:24)*size; continue; }
            if (cp=='*') {
                // Five-point star adapter for the P-star-DA wordmark.
                constexpr std::array<unsigned int,13> rows{64,64,224,224,8191,4094,2044,1016,1016,1848,3608,3084,2052};
                for(int row=0;row<13;++row) for(int col=0;col<13;++col)
                    if(rows[row]&(1u<<(12-col))) box(x+col*size,y+(row+3)*size,size,size,c);
                x+=15*size;continue;
            }
            const auto& glyphs=(message?a.messageFont:narrow?a.condensed:a.font).at("glyphs");
            const auto it=glyphs.find(std::to_string(cp));
            if(it==glyphs.end()) continue;
            const int slot=it->at("slot"), advance=it->at("advance");
            const int cell=message?32:24, columns=message?16:21;
            const float u=static_cast<float>((slot%columns)*cell), v=static_cast<float>((slot/columns)*cell);
            if(cp!=32) {
                const auto& path=message?a.messageFontPath:narrow?a.condensedPath:a.fontPath;
                const float pixels=static_cast<float>(cell);
                sprite(path,512,512,x+size,y+size,pixels*size,pixels*size,u,v,pixels,pixels,{0,0,0,.75f*c[3]});
                sprite(path,512,512,x,y,pixels*size,pixels*size,u,v,pixels,pixels,c);
            }
            x+=(cp==32 && spaceAdvance>0 ? spaceAdvance : advance)*size;
        }
    }
    void panel(float x,float y,float w,float h) {
        box(x,y,w,h,{.55f,.62f,.61f,1}); box(x+3,y+3,w-6,h-6,{.04f,.12f,.1f,.98f});
    }
    void options(const json& state,float x,float y,float step=29,Color selected=green) {
        int i=0;for(const auto& label:state.at("options")) {
            text(label,x,y+i*step,i==state.at("cursor").get<int>()?selected:white);
            if(i==state.at("cursor").get<int>()) text(">",x-20,y+i*step,selected); ++i;
        }
    }
};
std::string number(const json& p,const char* name) { return std::to_string(p.at(name).get<int>()); }
std::string upper(std::string s) {
    for(auto& ch:s) if(static_cast<unsigned char>(ch)<128) ch=static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    return s;
}
void gender(Canvas& c,const json& p,float x,float y,float size=1) {
    const bool male=p.at("gender")=="male";
    c.text(male?"\xe2\x99\x82":"\xe2\x99\x80",x,y,male?Color{0,.65f,1,1}:Color{1,.2f,.4f,1},size);
}
void party(Canvas& c,const json& state) {
    const std::string portraits=engine::env::get("PHLOSION_BATTLE_PORTRAIT_DIR").value_or("");
    float incoming=0;
    if(state.contains("presentation") && state["presentation"]["from"].is_object() &&
        (state["presentation"]["from"]["screen"]=="root" || state["presentation"].value("kind","")=="battle-open"))
        incoming=1-std::sqrt(state["presentation"]["progress"].get<float>());
    const float origin=c.ox;
    c.ox=origin+403*incoming*c.scale;
    constexpr std::array<float,4> emptyY{47,126,207,288};
    for(int i=0;i<4;++i) {
        const float y=emptyY[i];
        c.art("02071200",297,y,58,58,247,5,58,58);
        c.art("02071200",355,y,257,58,4,105,257,58);
        c.box(304,y+7,44,44,{0,0,0,1});
    }
    c.ox=origin-361*incoming*c.scale;
    for(int i=0;i<2;++i) {
        const auto& p=state.at("party")[i]; const float y=82.0f+i*136;
        c.art("02071200",41,y,240,100,4,5,240,100);
        c.art("02071200",41,y,58,58,247,5,58,58);
        c.sprite((std::filesystem::path(portraits)/p.at("portrait").get<std::string>()).generic_string(),64,64,47,y+7,44,44,0,0,64,64);
        const auto name=upper(p.at("name"));
        c.text(name,108,y+10,white,1,true);gender(c,p,108+c.textWidth(name,1,true),y+10,.8f);
        c.text("Lv",216,y+10,{1,.9f,0,1},.8f);c.text(number(p,"level"),237,y+10,white,.8f);
        c.text("HP",109,y+36,{1,.1f,.1f,1},.8f);
        c.box(140,y+42,117,10,{0,0,0,1});
        const float hp=p.at("hp").get<float>()/p.at("max_hp").get<float>();
        c.box(141,y+43,115*hp,8,hp>.5f?Color{0,.8f,0,1}:hp>.2f?Color{1,.8f,0,1}:Color{1,.1f,0,1});
        c.text(number(p,"hp")+" / "+number(p,"max_hp"),111,y+62);
        if(p.at("held_item")!="") c.text("ITEM",48,y+65,{1,.9f,0,1},.6f);
        const bool popup=state.at("screen")=="party-action" || state.at("screen")=="held-item";
        if((popup?state.at("pokemon"):state.at("cursor"))==i)
            c.art("00ed1200",38,y-2,244,104,3,3,244,104);
    }
    c.ox=origin;
    const auto screen=state.at("screen").get<std::string>();
    const bool popup=screen=="party-action" || screen=="held-item";
    for(int id:{940,941,942}) c.record(99,id);
    if(!popup) c.record(99,950);
    c.text(screen=="switch"?"Move to which position?":screen=="use-target"?"Use on which Pok\xc3\xa9mon?":
           screen=="give-target"?"Give to which POK\xc3\xa9MON?":
           screen=="party-action"?"Do what with "+upper(state["party"][state["pokemon"].get<int>()]["name"])+"?":
           "Choose a POK\xc3\xa9MON.",31,404,white,.9f);
    if(!popup) c.text("Exit",492,402,state.at("cursor")==2?green:white);
}
void typeBadge(Canvas& c,const std::string& type,float x,float y) {
    const auto path=engine::env::get("PHLOSION_BATTLE_MOVE_TYPE_PNG");
    if(!path) throw std::runtime_error("Summary requires the move type atlas");
    const std::unordered_map<std::string,std::array<int,2>> crops{
        {"dark",{6,162}}, {"psychic",{90,38}}, {"normal",{6,193}}};
    const auto found=crops.find(type);
    const auto crop=found==crops.end()?std::array<int,2>{173,38}:found->second;
    c.sprite(*path,258,258,x,y,79,27,static_cast<float>(crop[0]),static_cast<float>(crop[1]),79,27);
}
void summary(Canvas& c,const json& state) {
    const int page=state.at("summary_page"), pokemon=state.at("pokemon"), cursor=state.at("cursor");
    const bool info=state.at("move_info");
    const auto& p=state.at("party").at(pokemon);
    const auto& meta=p.at("summary");
    constexpr std::array<Color,3> colors{{{40/255.0f,200/255.0f,1,1},{55/255.0f,1,210/255.0f,1},{240/255.0f,1,5/255.0f,1}}};
    const Color yellow{1,.72f,0,1};
    const float left=-c.ox/c.scale,top=-c.oy/c.scale,wide=c.width/c.scale,bottom=top+c.height/c.scale;
    const Color background{.65f,.65f,.65f,1};
    c.box(left,top,wide,116-top,background);c.box(left,293,wide,bottom-293,background);
    c.box(left,116,19-left,177,background);c.box(214,116,left+wide-214,177,background);
    c.box(230,87,398,363,{0,0,0,1});
    c.box(14,298,211,160,{0,0,0,1});
    // Source frame art masks the model pane, without resizing either host's viewport.
    for(const auto& e:c.a.data["menus"]["83"]["sprites"]) {
        const int id=e.at("id");
        if((id>=0xda && id<=0xe6) || id==0x113) continue;
        if((id==0xf3 && page!=0) || (id==0xf5 && page!=1) || (id==0xf4 && page!=2)) continue;
        if(id==0x106 && (page!=1 || (info && state.value("battle",false)))) continue;
        if(id>=0x107 && id<=0x10a) continue;
        if((id==0x110 && page!=0) || (id==0x112 && page!=1) || (id==0x111 && page!=2)) continue;
        c.record(83,id,0,0,e.value("tinted",false)?colors[page]:white);
    }
    const int group=page==0?84:page==1?87:88;
    for(const auto& e:c.a.data["menus"][std::to_string(group)]["sprites"]) {
        const int id=e.at("id");
        if(id==0x1c9 && !info) continue;
        c.record(group,id,0,0,e.value("tinted",false)?colors[page]:white);
    }
    c.art("summary_frame",16,263,26,26,238,248,26,26);
    const auto name=upper(p.at("name"));
    c.text(name,36,316,white,1,true);
    gender(c,p,36+c.textWidth(name,1,true),316,.8f);
    c.text("/"+upper(meta.at("species")),36,337,white,1,true);
    c.text("Lv",145,337,yellow);c.text(number(p,"level"),170,337);
    c.text(upper(p.at("held_item")),36,392,white,.9f,true);
    c.art("summary_header",0,0,640,58,0,0,9,58);
    c.text("Exit",555,47);
    if(page==1 && !(info && state.value("battle",false)))c.text(info?"SWITCH":"INFO",430,47,white,.95f);
    if(page==0) {
        c.text("OT/",253,111,yellow);c.text(state["profile"]["name"],292,111);
        c.text("ID No.",440,111,yellow);c.text(state["profile"]["trainer_id"],504,111);
        c.text("TYPE/",253,136,yellow);typeBadge(c,p.at("type"),332,132);
        c.text(upper(meta.at("ability")),253,186);c.text(meta.at("ability_description"),253,206,white,.93f);
        const std::array<const char*,3> leftLabels{"HP","ATTACK","DEFENSE"},right{"SP. ATK","SP. DEF","SPEED"};
        const std::array<std::string,3> lv{number(p,"hp")+"/ "+number(p,"max_hp"),number(p,"attack"),number(p,"defense")};
        const std::array<const char*,3> keys{"special_attack","special_defense","speed"};
        for(int i=0;i<3;++i) {
            const float y=257+20.0f*i;
            c.text(leftLabels[i],253,y,yellow);c.text(lv[i],(i==0?453.0f:405.0f)-c.textWidth(lv[i]),y);
            c.text(right[i],473,y,yellow,.92f);
            const auto v=number(p,keys[i]);c.text(v,603-c.textWidth(v),y);
        }
        // The prototype stores level progress; these two species use the cubic growth curve.
        const int level=p.at("level"), base=level*level*level, next=(level+1)*(level+1)*(level+1);
        const int gained=(next-base)*p.value("exp_percent",0)/100;
        const float fraction=p.value("exp_percent",0)/100.0f;
        c.art("summary_frame",428,326,195*fraction,14,267,315,41,14);
        c.text("EXP POINTS",253,348,yellow);c.text("NEXT LV.",253,368,yellow);
        const auto exp=std::to_string(base+gained), remaining=std::to_string(next-base-gained);
        c.text(exp,603-c.textWidth(exp),348);c.text(remaining,603-c.textWidth(remaining),368);
        const auto nature=upper(meta.at("nature"));
        c.text(nature,253,402);c.text("nature.",263+c.textWidth(nature),402,yellow);
        c.text(meta.at("origin"),253,421);
    } else if(page==1) {
        for(std::size_t i=0;i<p["moves"].size();++i) {
            const auto& move=p["moves"][i];const float y=120+26.0f*static_cast<float>(i);
            if(info && state.at("move_swap")==static_cast<int>(i))c.box(235,y-2,388,25,{0,0,.55f,1});
            if(info && cursor==static_cast<int>(i))c.box(235,y-2,388,25,{.58f,0,0,1});
            typeBadge(c,move.at("type"),240,y-4);
            c.text(upper(move.at("name")),325,y,white,1,true);c.text("PP:",467,y);
            const auto pp=number(move,"pp")+"/ "+number(move,"max_pp");
            c.text(pp,605-c.textWidth(pp),y);
        }
        if(info) {
            const auto& move=p["moves"][cursor];
            const auto& detail=state["profile"]["move_details"].at(move.at("name").get<std::string>());
            c.text("POWER",267,249,yellow);c.text(move.at("power")==0?"---":number(move,"power"),382,249);
            c.text("ACCURACY",422,249,yellow);c.text(number(move,"accuracy"),546,249);
            c.text(detail.at("description"),248,276,white,.95f);
            const auto& contest=detail.at("contest");
            const auto category=contest.at("category").get<std::string>();
            const std::unordered_map<std::string,std::array<int,2>> badges{{"COOL",{84,56}},
                {"BEAUTY",{0,168}}, {"CUTE",{83,140}}, {"SMART",{84,112}}, {"TOUGH",{82,168}}};
            const auto badge=badges.at(category);
            c.art("summary_badges",247,358,79,27,static_cast<float>(badge[0]),static_cast<float>(badge[1]),79,27);

            for(int row=0;row<2;++row)for(int i=0;i<8;++i) {
                const bool filled=i<contest.at(row==0?"appeal":"jam").get<int>();
                c.art("summary_frame",409+26.0f*i,353+21.0f*row,25,19,filled?(row==0?335.0f:305.0f):365.0f,58,25,19);
            }
            c.text(contest.at("description"),248,398,white,.92f);
        }
    } else {
        c.text(std::to_string(meta.at("ribbons").size()),454,88);
    }
}
void items(Canvas& c,const json& state) {
    const int pocket=state.at("pocket"), cursor=state.at("screen")=="items"?state.at("cursor").get<int>():0;
    // Source callbacks select and tint a stack of five pocket tabs.
    for(const auto& e:c.a.data["menus"]["89"]["sprites"]) {
        const int id=e.at("id");
        if ((id>=0x1fa && id<=0x1fc) || id==0x213) c.record(89,id,0,32.0f*cursor);
        else if(id>=0x203&&id<=0x208) {
            constexpr std::array<Color,6> colors{{{.75f,.68f,.9f,1},{.6f,.8f,.86f,1},{.62f,.82f,.61f,1},{.85f,.78f,.61f,1},{.85f,.85f,.85f,1},{.85f,.85f,.85f,1}}};
            c.record(89,id,0,0,colors[id-0x203]);
        } else if(id>=0x20b&&id<=0x210) {
            if(id==0x20f-pocket) c.record(89,id);
        } else if(id!=0x211 && id!=0x212 && id!=0x215 && id!=0x216) c.record(89,id);
    }
    constexpr std::array<const char*,5> names{"ITEMS","BALLS","TMs","BERRIES","KEY ITEMS"};
    const bool potion=pocket==0 && state.at("potion_count").get<int>()>0;
    const auto page = [&](const json& pageState, float dx) {
        const auto name=names[pageState.at("pocket").get<int>()];
        c.clipLeft=273; c.clipRight=611;
        c.text(name,442-c.textWidth(name)/2+dx,51);
        const bool hasPotion=pageState.at("pocket")==0 && pageState.at("potion_count").get<int>()>0;
        if(hasPotion) { c.text("POTION",319+dx,153); c.text("x",556+dx,153,{1,.8f,0,1});c.text(number(pageState,"potion_count"),586+dx,153); }
        c.text("CANCEL",319+dx,hasPotion?185.0f:153.0f);
        c.clipLeft=-100000; c.clipRight=100000;
    };
    if(state.contains("presentation") && state["presentation"].value("kind","")=="pocket" &&
       state["presentation"]["from"].is_object()) {
        const auto& p=state["presentation"];
        const float travel=338*p["pocket_direction"].get<float>();
        const float progress=p["progress"];
        page(p["from"],-travel*progress); page(state,travel*(1-progress));
    } else page(state,0);
    if(potion && cursor==0) {c.text("Restores the HP of",27,341);c.text("a Pok\xc3\xa9mon by",27,365);c.text("20 points.",27,389);}
    else c.text(state.value("battle",false)?"Return to battle.":"Return to the field.",27,341,white,.9f);
    c.text("Left / Right: pockets",29,460,white,.65f);
}
float pdaOffset(float start,float seconds) {
    // 8004B278: proportional approach at 10/s, capped at 20 source pixels per
    // source update, with a one-pixel snap. Retail's normal 2/60 delta is applied
    // on each 60 Hz menu tick. Interpolate between those measured ticks.
    const float ticks=std::max(0.0f,seconds)*60;
    const auto step=[](float value) {
        const float move=std::clamp(-value/3,-20.0f,20.0f);
        const float next=value+move;
        return std::abs(next)<=std::abs(move) || std::abs(next)<1 ? 0.0f : next;
    };
    for(int i=0;i<std::min(60,static_cast<int>(ticks));++i) start=step(start);
    return start+(step(start)-start)*(ticks-std::floor(ticks));
}
}
void drawFieldMenuLayer(IRenderBackend& renderer,const json& state,int width,int height,
                        Assets& assets,float alpha,float slide,float seconds,
                        float selectionAge,int previousCursor,float pdaAge=1,bool shadeWorld=true,float pdaSeconds=0) {
    const auto screen=state.at("screen").get<std::string>(); if(screen.empty()||width<=0||height<=0)return;
    Canvas c(renderer,assets,width,height,screen=="root");
    c.alpha=alpha;
    const bool pda=screen=="pda" || screen=="snag" || screen=="mail" || screen=="mail-sort";
    const float wide=width/c.scale, extra=wide-640;
    if(pda) c.ox=0;
    if(screen=="root") c.ox+=slide*c.scale;
    IRenderBackend::DebugQuad shade{0,0,static_cast<float>(width),static_cast<float>(height),0,0,0,.4f*alpha};
    if(shadeWorld && screen!="summary") renderer.drawDebugQuads(&shade,1,width,height);
    const int cursor=state.at("cursor");
    if(screen=="root") {
        for(int id=97;id<=100;++id)c.record(65,id);
        const std::array<int,4> ids{101,3504,3505,3506};
        const std::array<std::string,4> labels{"POK\xc3\xa9MON","P*DA","ITEMS","EXIT"};
        for(int i=0;i<4;++i) {
            const float incoming=std::sqrt(std::clamp((selectionAge-3.0f/60)/(2.0f/60),0.0f,1.0f));
            const float outgoing=std::sqrt(std::clamp(selectionAge/(2.0f/60),0.0f,1.0f));
            const float dx=-30.0f*((i==previousCursor?1.0f:0.0f)*(1-outgoing)+(i==cursor?1.0f:0.0f)*incoming);
            c.record(65,ids[i],dx);
            c.text(labels[i],484+dx+(122-c.textWidth(labels[i]))/2,104.0f+i*43,i==cursor?green:dark);
        }
    } else if(pda) {
        shade={0,0,static_cast<float>(width),static_cast<float>(height),0,.025f,0,alpha};
        renderer.drawDebugQuads(&shade,1,width,height);
        // Widescreen adaptation: animated signal across the complete viewport.
        const float drift=std::fmod(seconds*12,12.0f);
        std::vector<IRenderBackend::DebugQuad> lines;
        for(float y=-12+drift;y<480;y+=4) {
            const float intensity=.19f+.20f*(.5f+.5f*std::sin(y*.025f-seconds*1.7f));
            lines.push_back({0,c.oy+y*c.scale,static_cast<float>(width),c.scale,0,intensity,0,alpha});
        }
        renderer.drawDebugQuads(lines.data(),lines.size(),width,height);
        c.oy+=(slide+pdaOffset(-100,pdaAge))*c.scale;
        c.strip("0b4f1200",0,0,wide,100,0,0,640,100,250,382);
        c.record(113,1076,extra);
        c.text(screen=="pda"?"P*DA":screen=="snag"?"Snag List":state["profile"]["name"].get<std::string>()+"'s e-mail",54,44,green);
        c.text("Cancel",535+extra,47,white,.8f);
        c.oy-=pdaOffset(-100,pdaAge)*c.scale;
        if(screen=="pda") {
            const float profileOffset=pdaOffset(300,pdaAge);
            c.ox+=profileOffset*c.scale;
            c.record(151,1760,extra);c.record(151,1762,extra);
            c.ox-=profileOffset*c.scale;
            c.art("0b511200",0,392,wide,4,3,284,120,4);
            c.art("0b511200",0,439,wide,4,3,284,120,4);
            c.record(154,1780);
            c.art("0b511200",70,399,504+extra,36,70,245,35,36);
            c.record(154,1782,extra);
            const float panelAlpha=c.alpha;
            c.alpha*=std::clamp(pdaAge*3,0.0f,1.0f);
            for(int i=0;i<3;++i) {
                const auto label=state["options"][i].get<std::string>();c.text(label,69,149.0f+56*i);
                c.art("0b511200",77+c.textWidth(label),148.0f+56*i,18,22,96,291,18,22);
            }
            // Retail snaps the three concentric rings to the selected row.
            // Private rotation banks preserve the original crops and pivot.
            for (const auto& ring : assets.cursor.at("rings")) {
                float phase=std::fmod(pdaSeconds/ring.at("period").get<float>(),1.0f);
                if (phase<0) phase+=1;
                const int frame=static_cast<int>(std::round(phase*720))%720;
                c.sprite((assets.root/"cursor"/ring.at("file").get<std::string>()).generic_string(),
                    1728,960,13.5f,132.5f+56*cursor,48,48,(frame%36)*48.0f,(frame/36)*48.0f,48,48);
            }
            c.alpha=panelAlpha;
            c.ox+=profileOffset*c.scale;
            const auto& p=state["profile"];c.text(p["name"],494+extra,193,green);
            c.text("IDNo. "+p["trainer_id"].get<std::string>(),494+extra,232,white,.85f);
            c.text("Pok\xc3\xa9mon Dollars",378+extra,274,green,.8f);c.text(number(p,"money"),549+extra,274);
            c.text("Pok\xc3\xa9 Coupon",378+extra,298,green,.8f);c.text(number(p,"coupons")+" pts",567+extra,298,white,.8f);
            c.text("Play Time",378+extra,322,green,.8f);
            const int playSeconds=state.at("play_seconds");std::ostringstream time;
            time<<std::setfill('0')<<std::setw(2)<<playSeconds/3600<<":"<<std::setw(2)<<(playSeconds/60)%60;
            c.text(time.str(),549+extra,322);
            c.ox-=profileOffset*c.scale;
            constexpr std::array<const char*,3> help{"Display Snagged POK\xc3\xa9MON data.","Read received e-mail.","Return to the field menu."};
            c.text(help[cursor],39,407);
        } else if(screen=="snag") {
            c.box(40,130,560+extra,312,{0,.08f,.04f,1});
            c.strip("06271200",40,130,560+extra,48,0,0,560,48,280,24);
            c.strip("06271200",40,178,560+extra,244,0,48,560,112,280,24);
            c.strip("06271200",40,422,560+extra,20,0,160,560,20,280,24);
            c.text("PKMN",146,149);c.text("TRAINER",338+extra/2,149);
            for(const auto rect:std::array<std::array<float,2>,3>{{{62,49},{120,125},{254,303}}}) {
                c.box(rect[0],180,rect[1]+(rect[0]==254?extra:0),24,{.85f,.3f,0,1});
                c.box(rect[0]+1,181,rect[1]-2+(rect[0]==254?extra:0),22,{.13f,.025f,0,1});
            }
        } else {
            for(const auto& e:assets.data["menus"]["115"]["sprites"]) {
                const int id=e.at("id");
                if((id<=1121 && id!=1091 && id!=1092) || id==1132 || id==1133 || id==1134 || id==1135 || id==1136 ||
                   id==1169 || id==1170) {
                    const float x=e["xy"][0], y=e["xy"][1], w=e["size"][0], h=e["size"][1];
                    if(id>=1102 && id<=1111)
                        c.strip(e["texture"],x+extra/2,y,w+extra/2,h,e["crop"][0],e["crop"][1],e["crop"][2],e["crop"][3],12,12);
                    else if(id>=1112 && id<=1121)
                        c.strip(e["texture"],x,y,w+extra/2,h,e["crop"][0],e["crop"][1],e["crop"][2],e["crop"][3],55,8);
                    else if(id==1097 || id==1098 || id==1132 || id==1133)
                        c.art(e["texture"],x+(id==1098?extra/2:0),y,w+(id==1132 || id==1133?extra:extra/2),h,
                            e["crop"][0],e["crop"][1],e["crop"][2],e["crop"][3]);
                    else c.record(115,id,id==1090 || id==1101 || id==1134?extra:
                        id==1095 || id==1100?extra/2:id==1135 || id==1169?extra*.75f:
                        id==1136 || id==1170?extra/4:0);
                }
            }
            c.text(state.at("mail_oldest_first").get<bool>()?"Oldest Order":"Newest Order",302+extra,97,green,.8f);
            c.text("1/1",545+extra,97,green,.8f);
            c.text("Sort",173+extra/4,420,screen=="mail"&&cursor==0?green:white);
            c.text("Cancel",406+extra*.75f,420,screen=="mail"&&cursor==1?green:white);
            if(screen=="mail-sort") {c.panel(187+extra/2,161,282,137);c.options(state,223+extra/2,180);}
        }
    } else if(screen=="items" || screen=="item-action" || screen=="toss") {
        items(c,state);
        if(screen=="item-action") {c.panel(51,142,184,state.value("battle",false)?79.0f:137.0f);c.options(state,86,153);}
        if(screen=="toss") {
            c.panel(50,151,527,137);c.text("Toss "+number(state,"toss_count")+" Potion(s)?",74,166);
            c.text("Left / Right: amount",74,200,white,.75f);c.options(state,444,216);
        }
    } else if(screen=="message") {
        c.panel(28,346,584,103);c.text(state.at("message"),47,366,white,.85f);
        c.text("Enter / A: continue",47,409,green,.7f);
    } else if(screen=="summary") {
        summary(c,state);
    } else {
        party(c,state);
        if(screen=="party-action" || screen=="held-item") {
            const bool four=state.at("options").size()==4;
            c.menu(four?107:108);
            int row=0;
            for(const auto& label:state.at("options")) {
                const float y=(four?332.0f:356.0f)+27*row;
                c.text(label,449,y);
                if(row==cursor)c.text(">",428,y,{1,.08f,.04f,1});
                ++row;
            }
        }
    }
    c.flush();
}
int fieldMenuOptionAt(const json& state,int x,int y,int width,int height) {
    if(width<=0 || height<=0 || x<0 || y<0 || x>=width || y>=height) return -1;
    if(state.at("presentation").value("progress",1.0f)<1) return -1;
    const float scale=std::min(width/640.0f,height/480.0f);
    const float px=(x-(width-640*scale)/2)/scale, py=(y-(height-480*scale)/2)/scale;
    const auto hit=[&](float left,float top,float w,float h){return px>=left&&px<left+w&&py>=top&&py<top+h;};
    const auto screen=state.at("screen").get<std::string>();
    const int count=static_cast<int>(state.at("options").size());
    if(screen=="message") return hit(28,346,584,103)?0:-1;
    if(screen=="party-action" || screen=="held-item") {
        const float top=count==4?329.0f:353.0f;
        for(int i=0;i<count;++i)if(hit(420,top+27*i,190,27))return i;
    } else if(screen=="party" || screen=="use-target" || screen=="give-target" || screen=="switch") {
        for(int i=0;i<2;++i)if(hit(41,82+136.0f*i,240,100))return i;
        if(hit(458,389,150,48))return 2;
    } else if(screen=="items") {
        for(int i=0;i<count;++i)if(hit(280,145+32.0f*i,330,32))return i;
    } else if(screen=="item-action") {
        for(int i=0;i<count;++i)if(hit(60,148+29.0f*i,168,29))return i;
    } else if(screen=="summary") {
        if(hit(530,36,93,38))return -2;
        if(state.at("summary_page")==1 && !state.at("move_info").get<bool>() && hit(388,36,123,38))return 0;
    }
    return -1;
}
Assets& fieldAssets() {
    const auto root=engine::env::get("PHLOSION_FIELD_UI_ROOT");
    if(!root) throw std::runtime_error("Field menu requires PHLOSION_FIELD_UI_ROOT");
    static std::unordered_map<std::string,std::unique_ptr<Assets>> cache;
    auto& assets=cache[*root];if(!assets) assets=std::make_unique<Assets>(*root);
    return *assets;
}
void drawFieldMenuWorld(IRenderBackend& renderer,const json& state,int width,int height,FieldSummaryModel& model) {
    if(width<=0 || height<=0) return;
    const auto& p=state.at("presentation");
    const json* shown=&state;float alpha=p.at("progress");
    if(state.at("screen")!="summary") {
        if(!p.at("from").is_object() || p["from"]["screen"]!="summary")return;
        shown=&p.at("from");alpha=1-alpha;
    }
    Canvas c(renderer,fieldAssets(),width,height,false);c.alpha=alpha;
    c.box(19,116,195,177,{0,0,0,1});
    for(int id=0xda;id<=0xe6;++id)c.record(83,id);
    c.flush();
    model.draw(renderer,shown->at("party").at(shown->at("pokemon").get<int>()).at("name"),
        p.at("model_seconds"),width,height,c.ox+116.5f*c.scale,c.oy+204.5f*c.scale,alpha);
}
void drawFieldMenuOverlay(IRenderBackend& renderer,const json& state,int width,int height) {
    if(width<=0 || height<=0) return;
    auto* assets=&fieldAssets();
    const auto& p=state.at("presentation");
    const float t=p.at("progress"), seconds=p.at("seconds");
    const auto kind=p.value("kind",std::string());
    if(kind=="pocket" && p.at("from").is_object()) {
        drawFieldMenuLayer(renderer,state,width,height,*assets,1,0,seconds,
            p.at("selection_age"),p.at("previous_cursor"));
        return;
    }
    if(kind=="pda-open" && p.at("from").is_object()) {
        const float age=p.at("age");
        if(age<.25f) {
            const float phase=age/.25f;
            IRenderBackend::DebugQuad shade{0,0,static_cast<float>(width),static_cast<float>(height),0,0,0,.4f};
            renderer.drawDebugQuads(&shade,1,width,height);
            drawFieldMenuLayer(renderer,p.at("from"),width,height,*assets,1-phase,
                160*std::sqrt(phase),seconds,1,p["from"]["cursor"],1,false);
        } else if(age<.25f+29.0f/30) {
            Canvas c(renderer,*assets,width,height,false);
            IRenderBackend::DebugQuad shade{0,0,static_cast<float>(width),static_cast<float>(height),0,0,0,.4f};
            renderer.drawDebugQuads(&shade,1,width,height);
            const int frame=std::clamp(static_cast<int>((age-.25f)*30),0,29);
            const auto& entry=assets->device["frames"][frame];
            const auto& atlas=assets->device["atlases"][entry["page"].get<int>()];
            const auto& crop=entry["crop"];
            c.sprite((assets->root/"device"/atlas["file"].get<std::string>()).generic_string(),
                1920,1920,0,0,640,480,crop[0],crop[1],640,480);
            c.flush();
        } else {
            drawFieldMenuLayer(renderer,state,width,height,*assets,1,0,seconds,
                p.at("selection_age"),p.at("previous_cursor"),age-.25f-29.0f/30,true,p.at("pda_seconds"));
        }
        return;
    }
    if(p.at("from").is_object() && t<1) {
        const auto& from=p.at("from");
        const bool rootFrom=from.at("screen")=="root";
        drawFieldMenuLayer(renderer,from,width,height,*assets,1-t,
            rootFrom?160*std::sqrt(t):-12*t,seconds,1,from.at("cursor"),1,true,p.at("pda_seconds"));
    }
    const bool rootTo=state.at("screen")=="root";
    drawFieldMenuLayer(renderer,state,width,height,*assets,t,
        rootTo?160*(1-std::sqrt(t)):12*(1-t),seconds,
        p.at("selection_age"),p.at("previous_cursor"),1,true,p.at("pda_seconds"));
}
void drawWorldMap(IRenderBackend& renderer, const json& state, int width, int height) {
    if (state.at("visible")) {
        Canvas c(renderer, fieldAssets(), width, height, false);
        c.a.loadWorldMap();
        c.a.loadMessageFont();
        IRenderBackend::DebugQuad background{0,0,static_cast<float>(width),static_cast<float>(height),.035f,.065f,.06f,1};
        renderer.drawDebugQuads(&background,1,width,height);
        const int age = state.at("map_age");
        // Retail callbacks 80024308/80024cdc clamp and reverse at the limits.
        const int spreadTick = age%34, alphaTick = age%48;
        const float spread = spreadTick<=17 ? 12+.5f*std::min(spreadTick,16) :
                                             20-.5f*std::min(spreadTick-17,16);
        const float centerAlpha = (alphaTick<=24 ? std::max(64,255-8*alphaTick) :
                                                   std::min(255,64+8*(alphaTick-24)))/255.0f;
        for (const auto& record : c.a.worldMap.at("records")) {
            const int id = std::stoi(record.at("id").get<std::string>(),nullptr,16);
            float x=record["xy"][0], y=record["xy"][1];
            if (!record.contains("texture")) {
                const std::string text = id==0x91c ? c.a.worldMap.at("description").at("text").get<std::string>() :
                                         id==0xca9 ? "Select" : id==0xcaa ? "Cancel" : "";
                c.text(text,x,y,white,1,false,id==0x91c,
                       id==0x91c ? c.a.worldMap.at("description").at("space_advance").get<float>() : 0.0f);
                continue;
            }
            Color color{1,1,1,record.at("alpha").get<float>()};
            if (id==0x91a) { x=517; y=259; color[3]=centerAlpha; }
            else if (id==0x935) y=266;
            else if (id==0x936) x=524;
            else if (id>=0x931 && id<=0x934) {
                x=std::trunc(518+(id>=0x933 ? spread : -spread));
                y=std::trunc(260+(id==0x932 || id==0x934 ? spread : -spread));
            }
            const auto& t = c.a.worldMap.at("textures").at(record.at("texture").get<std::string>());
            c.sprite((c.a.root/"world-map"/t.at("file").get<std::string>()).generic_string(),
                     t["size"][0],t["size"][1],x,y,record["size"][0],record["size"][1],
                     record["source_rect"][0],record["source_rect"][1],
                     record["source_rect"][2],record["source_rect"][3],color);
        }
        c.flush();
    }
    const float fade=state.at("fade");
    if (fade>0) {
        IRenderBackend::DebugQuad black{0,0,static_cast<float>(width),static_cast<float>(height),0,0,0,fade};
        renderer.drawDebugQuads(&black,1,width,height);
    }
}
void drawStoryDialogue(IRenderBackend& renderer, const std::string& text, bool waiting, int width, int height) {
    if (text.empty()) return;
    Canvas canvas(renderer, fieldAssets(), width, height, false);
    canvas.a.loadMessageFont();
    canvas.ox = 0;
    const float panelWidth = width / canvas.scale - 106;
    std::vector<IRenderBackend::DebugQuad> panel;
    cyberpunk::presentation::appendColosseumMessagePanel(panel, 53*canvas.scale, canvas.oy+303*canvas.scale,
        panelWidth*canvas.scale, 121*canvas.scale, canvas.scale);
    for (std::size_t first=0; first<panel.size(); first+=3500)
        renderer.drawDebugQuads(panel.data()+first,std::min<std::size_t>(3500,panel.size()-first),width,height);
    canvas.text(text, 53, 303, white, 1.0f, false, true);
    if (waiting) for (int row=0;row<6;++row)
        canvas.box(53+panelWidth-14+row, 415.0f+row, 12.0f-2*row, 1, white);
    canvas.flush();
}
void drawInteriorOverlay(IRenderBackend& renderer, const std::string& text, bool waiting,
    int choice, float fade, int width, int height) {
    drawStoryDialogue(renderer,text,waiting && choice < 0,width,height);
    Canvas canvas(renderer,fieldAssets(),width,height,false);
    if (choice >= 0) {
        canvas.a.loadChoice();
        // Retail menu 0x12, anchored beside the full-width dialogue margin.
        canvas.ox = 0;
        const auto& atlas = canvas.a.choicePath;
        canvas.sprite(atlas,186,87,68,210,121,66,155,28,29,29,{1,1,1,179.0f/255});
        canvas.sprite(atlas,186,87,52,202,151,83,2,2,151,83);
        canvas.text("YES",113,217);
        canvas.text("NO",113,246);
        canvas.sprite(atlas,186,87,78,217.0f+choice*29,30,23,155,1,30,23);
    }
    if (fade > 0) {
        canvas.ox=0; canvas.oy=0;
        canvas.box(0,0,width/canvas.scale,height/canvas.scale,{0,0,0,fade});
    }
    canvas.flush();
}
} // namespace cyberpunk::field::presentation
