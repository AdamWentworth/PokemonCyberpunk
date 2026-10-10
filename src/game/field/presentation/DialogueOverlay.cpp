#include "game/field/presentation/DialogueOverlay.h"
#include "game/field/presentation/FieldUiCanvas.h"
#include "game/presentation/ColosseumMessagePanel.h"
#include <cmath>

namespace cyberpunk::field::presentation {
using namespace detail;
void drawStoryDialogue(IRenderBackend& renderer, const std::string& text, bool waiting, int width, int height, FieldUiResources& resources) {
    if (text.empty()) return;
    Canvas canvas(renderer, resources.assets(), width, height, false);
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
    int choice, float fade, int width, int height, FieldUiResources& resources) {
    drawStoryDialogue(renderer,text,waiting && choice < 0,width,height,resources);
    Canvas canvas(renderer,resources.assets(),width,height,false);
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
