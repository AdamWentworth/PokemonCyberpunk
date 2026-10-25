#pragma once
#include "game/field/presentation/FieldUiAssets.h"
#include "engine/render/IRenderBackend.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace cyberpunk::field::presentation::detail {
using json = nlohmann::json;
using Color = std::array<float, 4>;
inline constexpr Color white{1,1,1,1}, green{.12f,1,0,1}, dark{.12f,.32f,.37f,1};
struct Canvas {
    IRenderBackend& renderer;
    const FieldUiAssets& a;
    int width, height;
    float scale, ox, oy, alpha = 1;
    float clipLeft = -100000, clipRight = 100000;
    std::vector<IRenderBackend::DebugSprite> sprites;
    Canvas(IRenderBackend& r, const FieldUiAssets& assets, int w, int h, bool root)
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
            if(i==state.at("cursor").get<int>()) text(">",x-20,y+i*step,selected);
            ++i;
        }
    }
};
} // namespace cyberpunk::field::presentation::detail
