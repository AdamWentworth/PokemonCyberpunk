#pragma once
#include <algorithm>
#include <array>

namespace cyberpunk::battle {
enum class CallCommand { None, Dodge, Block, Calm };
constexpr const char* callCommandName(CallCommand command) {
    return command==CallCommand::Dodge ? "dodge" : command==CallCommand::Block ? "block" : command==CallCommand::Calm ? "calm down" : "none";
}
// Game-owned prototype rules; design targets and choices: docs/design/CALL_COMMANDS.md.
constexpr int callPriority(CallCommand command) { return command==CallCommand::Block ? 4 : 0; }
inline float callDodgeChance(int defenderSpeed, int attackerSpeed) {
    constexpr std::array<std::array<float,2>,7> curve{{
        {1.0f,0.0f},{1.1f,.15f},{1.25f,.25f},{1.5f,.40f},
        {2.0f,.60f},{2.5f,.75f},{4.0f,.90f}}};
    const float ratio=float(std::max(1,defenderSpeed))/std::max(1,attackerSpeed);
    if(ratio<=1) return 0;
    for(std::size_t i=1;i<curve.size();++i)
        if(ratio<curve[i][0]) {
            const auto& a=curve[i-1]; const auto& b=curve[i];
            return a[1]+(b[1]-a[1])*(ratio-a[0])/(b[0]-a[0]);
        }
    return .90f;
}
inline float callBlockReduction(float defense,float offense) {
    defense=std::max(1.0f,defense); offense=std::max(1.0f,offense);
    return std::clamp(defense/(defense+offense),.20f,.90f);
}
inline float accuracyStageMultiplier(int stage) {
    stage=std::clamp(stage,-6,6);
    return stage>=0 ? (3.0f+stage)/3.0f : 3.0f/(3.0f-stage);
}
inline float callHitChance(float ordinaryChance,float dodgeChance,bool alwaysHits) {
    return alwaysHits ? 100.0f : std::clamp(ordinaryChance,0.0f,100.0f)*(1.0f-dodgeChance);
}
}
