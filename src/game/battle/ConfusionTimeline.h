#pragma once

namespace cyberpunk::battle::confusion {

// 60 Hz presentation aligned to the armed Willie/Espeon retail capture.
// The attack package's visible tail is ended at the native damage-camera cut.
inline constexpr int attackAnimationTick = 64;
inline constexpr int attackVfxTick = 101;
inline constexpr int damageVfxTick = 198;
// The damage package's large impact begins at 700 ms (42 ticks); the retail
// target launches about seven source frames after that flash, not with the opening ripple.
inline constexpr int recoilTick = damageVfxTick + 56;
inline constexpr float recoilPlaybackRate = 1.25f;
inline constexpr int completionTick = 430;
// The armed retail replay faints Zigzagoon. Its camera follows that root
// movement after this sample; hold the last common shot for nonlethal hits.
inline constexpr int lastNonlethalCameraFrame = 254;

} // namespace cyberpunk::battle::confusion
