#pragma once

namespace cyberpunk::battle::bite {

// Draw-frame offsets from the armed Willie Bite capture, played at 60 Hz.
// The source camera cuts to Umbreon at 55 and Zigzagoon at 160; action delay
// starts at one, so the corresponding game ticks are one greater.
inline constexpr int attackerCameraTick = 56;
inline constexpr int attackAnimationTick = 110;
inline constexpr int attackVfxTick = 120;
inline constexpr int damageVfxTick = 161;
inline constexpr int recoilTick = damageVfxTick + 20;
inline constexpr int completionTick = 547;

} // namespace cyberpunk::battle::bite
