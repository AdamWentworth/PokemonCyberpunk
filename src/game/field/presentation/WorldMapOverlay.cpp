#include "game/field/presentation/WorldMapOverlay.h"
#include "game/field/presentation/FieldUiCanvas.h"
#include "game/presentation/ColosseumMessagePanel.h"
#include <cmath>

namespace cyberpunk::field::presentation {
using namespace detail;
void drawWorldMap(IRenderBackend& renderer, const json& state, int width, int height, FieldUiResources& resources) {
    if (state.at("visible")) {
        Canvas c(renderer, resources.assets(), width, height, false);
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
} // namespace cyberpunk::field::presentation
