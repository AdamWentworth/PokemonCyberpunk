#include "FieldMenuOverlay.h"
#include "engine/core/Environment.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace cyberpunk::preview {
namespace {
using json = nlohmann::json;
using Color = std::array<float, 4>;
constexpr Color white{1,1,1,1}, green{.12f,1,0,1}, dark{.12f,.32f,.37f,1};
struct Assets {
    std::filesystem::path root;
    json data, font, device;
    std::string fontPath;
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
    float textWidth(const std::string& value,float size=1) const {
        float result=0;
        for(std::size_t i=0;i<value.size();) {
            unsigned int cp=static_cast<unsigned char>(value[i++]);
            if(cp>=0xc0 && cp<0xe0 && i<value.size()) cp=((cp&31)<<6)|(static_cast<unsigned char>(value[i++])&63);
            else if(cp>=0xe0 && i+1<value.size()) {
                const auto b=static_cast<unsigned char>(value[i++]);
                cp=((cp&15)<<12)|((b&63)<<6)|(static_cast<unsigned char>(value[i++])&63);
            }
            if(cp=='*') { result+=15*size; continue; }
            const auto it=a.font.at("glyphs").find(std::to_string(cp));
            if(it!=a.font.at("glyphs").end()) result+=it->at("advance").get<float>()*size;
        }
        return result;
    }
    void text(const std::string& value,float x,float y,Color c=white,float size=1) {
        for (std::size_t i=0;i<value.size();) {
            unsigned int cp=static_cast<unsigned char>(value[i++]);
            if (cp>=0xc0 && cp<0xe0 && i<value.size()) cp=((cp&31)<<6)|(static_cast<unsigned char>(value[i++])&63);
            else if (cp>=0xe0 && i+1<value.size()) {
                const auto b=static_cast<unsigned char>(value[i++]);
                cp=((cp&15)<<12)|((b&63)<<6)|(static_cast<unsigned char>(value[i++])&63);
            }
            if (cp=='\n') { y+=24*size; continue; }
            if (cp=='*') {
                // Five-point star adapter for the P-star-DA wordmark.
                constexpr std::array<unsigned int,13> rows{64,64,224,224,8191,4094,2044,1016,1016,1848,3608,3084,2052};
                for(int row=0;row<13;++row) for(int col=0;col<13;++col)
                    if(rows[row]&(1u<<(12-col))) box(x+col*size,y+(row+3)*size,size,size,c);
                x+=15*size;continue;
            }
            const auto it=a.font.at("glyphs").find(std::to_string(cp));
            if(it==a.font.at("glyphs").end()) continue;
            const int slot=it->at("slot"), advance=it->at("advance");
            const float u=static_cast<float>((slot%21)*24), v=static_cast<float>((slot/21)*24);
            if(cp!=32) {
                sprite(a.fontPath,512,512,x+size,y+size,24*size,24*size,u,v,24,24,{0,0,0,.75f*c[3]});
                sprite(a.fontPath,512,512,x,y,24*size,24*size,u,v,24,24,c);
            }
            x+=advance*size;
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
void party(Canvas& c,const json& state) {
    const std::string portraits=engine::env::get("PHLOSION_BATTLE_PORTRAIT_DIR").value_or("");
    for(int i=0;i<4;++i) {
        const float y=48.0f+i*84;
        c.art("02071200",295,y,58,58,247,5,58,58);
        c.art("02071200",353,y,257,58,4,105,257,58);
        c.box(302,y+7,44,44,{0,0,0,1});
    }
    for(int i=0;i<2;++i) {
        const auto& p=state.at("party")[i]; const float y=84.0f+i*144;
        c.art("02071200",40,y,240,100,4,5,240,100);
        c.art("02071200",40,y,58,58,247,5,58,58);
        c.sprite((std::filesystem::path(portraits)/p.at("portrait").get<std::string>()).generic_string(),64,64,47,y+7,44,44,0,0,64,64);
        c.text(p.at("name"),108,y+10,white,.8f);
        c.text("Lv"+number(p,"level"),221,y+10,{1,.9f,0,1},.8f);
        c.text("HP",109,y+36,{1,.1f,.1f,1},.8f);
        c.box(140,y+42,117,10,{0,0,0,1});
        const float hp=p.at("hp").get<float>()/p.at("max_hp").get<float>();
        c.box(141,y+43,115*hp,8,hp>.5f?Color{0,.8f,0,1}:hp>.2f?Color{1,.8f,0,1}:Color{1,.1f,0,1});
        c.text(number(p,"hp")+" / "+number(p,"max_hp"),111,y+62);
        if(p.at("held_item")!="") c.text("ITEM",48,y+65,{1,.9f,0,1},.6f);
        if(state.at("cursor")==i && (state.at("screen")=="party" || state.at("screen")=="switch" ||
           state.at("screen")=="use-target" || state.at("screen")=="give-target"))
            c.art("00ed1200",38,y-2,244,104,3,3,244,104);
    }
    c.menu(99);
    const auto screen=state.at("screen").get<std::string>();
    c.text(screen=="switch"?"Move to which position?":screen=="use-target"?"Use on which Pok\xc3\xa9mon?":
           screen=="give-target"?"Give to which Pok\xc3\xa9mon?":"Choose a Pok\xc3\xa9mon.",31,404,white,.9f);
    c.text("Exit",492,402,state.at("cursor")==2?green:white);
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
    else c.text("Return to the field.",27,341,white,.9f);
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
                        float selectionAge,int previousCursor,float pdaAge=1,bool shadeWorld=true) {
    const auto screen=state.at("screen").get<std::string>(); if(screen.empty()||width<=0||height<=0)return;
    Canvas c(renderer,assets,width,height,screen=="root");
    c.alpha=alpha;
    const bool pda=screen=="pda" || screen=="snag" || screen=="mail" || screen=="mail-sort";
    const float wide=width/c.scale, extra=wide-640;
    if(pda) c.ox=0;
    if(screen=="root") c.ox+=slide*c.scale;
    IRenderBackend::DebugQuad shade{0,0,static_cast<float>(width),static_cast<float>(height),0,0,0,.4f*alpha};
    if(shadeWorld) renderer.drawDebugQuads(&shade,1,width,height);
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
            const float cursorPhase=std::min(selectionAge*12,1.0f);
            const float cursorY=142.0f+56*(previousCursor+(cursor-previousCursor)*cursorPhase);
            const float ring=32+10*std::fmod(seconds,1.0f);
            c.art("0b511200",20-(ring-32)/2,cursorY-(ring-32)/2,ring,ring,3,291,32,32,{1,1,1,.35f});
            c.art("0b511200",20,cursorY,32,32,3,291,32,32);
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
        if(screen=="item-action") {c.panel(51,142,184,137);c.options(state,86,153);}
        if(screen=="toss") {
            c.panel(50,151,527,137);c.text("Toss "+number(state,"toss_count")+" Potion(s)?",74,166);
            c.text("Left / Right: amount",74,200,white,.75f);c.options(state,444,216);
        }
    } else if(screen=="message") {
        c.panel(28,346,584,103);c.text(state.at("message"),47,366,white,.85f);
        c.text("Enter / A: continue",47,409,green,.7f);
    } else if(screen=="summary") {
        const auto& p=state["party"][state["pokemon"].get<int>()];
        c.panel(26,28,588,421);c.text(p.at("name"),49,45,green,1.2f);
        c.text("Lv"+number(p,"level")+"   "+p.at("type").get<std::string>(),49,82);
        c.text("HP   "+number(p,"hp")+" / "+number(p,"max_hp"),49,116);
        c.text("Held item: "+(p["held_item"]==""?std::string("None"):p["held_item"].get<std::string>()),49,150);
        const std::array<const char*,5> stats{"attack","defense","special_attack","special_defense","speed"};
        const std::array<const char*,5> labels{"Attack","Defense","Sp. Attack","Sp. Defense","Speed"};
        for(int i=0;i<5;++i)c.text(std::string(labels[i])+"  "+number(p,stats[i]),374,85.0f+32*i,white,.85f);
        for(std::size_t i=0;i<p["moves"].size();++i) {
            const auto& m=p["moves"][i];const float y=239+33.0f*static_cast<float>(i);
            c.text(m["name"],49,y);c.text(number(m,"pp")+" / "+number(m,"max_pp")+" PP",374,y);
        }
        c.text("Escape / B: back",49,413,green,.8f);
    } else {
        party(c,state);
        if(screen=="party-action" || screen=="held-item") {
            c.menu(screen=="party-action"?107:108);c.options(state,449,screen=="party-action"?332.0f:356.0f,27);
        }
    }
    c.flush();
}
void drawFieldMenuOverlay(IRenderBackend& renderer,const json& state,int width,int height) {
    if(width<=0 || height<=0) return;
    const auto root=engine::env::get("PHLOSION_FIELD_UI_ROOT");
    if(!root) throw std::runtime_error("Field menu requires PHLOSION_FIELD_UI_ROOT");
    static std::unordered_map<std::string,std::unique_ptr<Assets>> cache;
    auto& assets=cache[*root];if(!assets) assets=std::make_unique<Assets>(*root);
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
                p.at("selection_age"),p.at("previous_cursor"),age-.25f-29.0f/30);
        }
        return;
    }
    if(p.at("from").is_object() && t<1) {
        const auto& from=p.at("from");
        const bool rootFrom=from.at("screen")=="root";
        drawFieldMenuLayer(renderer,from,width,height,*assets,1-t,
            rootFrom?160*std::sqrt(t):-12*t,seconds,1,from.at("cursor"));
    }
    const bool rootTo=state.at("screen")=="root";
    drawFieldMenuLayer(renderer,state,width,height,*assets,t,
        rootTo?160*(1-std::sqrt(t)):12*(1-t),seconds,
        p.at("selection_age"),p.at("previous_cursor"));
}
} // namespace cyberpunk::preview
