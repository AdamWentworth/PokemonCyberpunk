#include "game/battle/presentation/BattleWazaCamera.h"

#include "game/battle/presentation/BattleIdleCamera.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace cyberpunk::battle::presentation {
namespace {

constexpr float units = .1f;
constexpr float radiansToDegrees = 180.0f / std::numbers::pi_v<float>;
constexpr std::array<float, 8> fovWeights{
    .2f, .25f, .2f, .1f, .05f, .05f, .05f, .1f};
constexpr std::array<int, 8> fovInitialFlags{6, 4, 1, 1, 1, 2, 4, 1};

struct NativeFovSection {
    int mode, durationMask;
    std::array<float, 3> thresholds;
    int initialMixFlags, endMixFlags, timingMode;
};
struct NativeFovPattern {
    float weight;
    std::array<NativeFovSection, 2> sections;
};

// Literal GC6E01 records at 0x80371F60 (short) and 0x803721C0 (long).
// The long weights exceed one; the native scan does not normalize them.
constexpr std::array<NativeFovPattern, 8> shortPatterns{{
    {.2f, {{{3, 13, {.2f, 0, .7f}, 6, 1, 1}, {4, 5, {.8f, 0, .2f}, 0, 2, 1}}}},
    {.25f, {{{3, 13, {.3f, 0, .4f}, 4, 2, 2}, {0, 0, {}, 0, 0, 0}}}},
    {.2f, {{{1, 0, {}, 1, 0, 0}, {4, 5, {.8f, 0, .2f}, 0, 2, 1}}}},
    {.1f, {{{4, 13, {.1f, 0, .2f}, 1, 2, 2}, {0, 0, {}, 0, 0, 0}}}},
    {.05f, {{{1, 0, {}, 1, 0, 0}, {0, 0, {}, 0, 0, 0}}}},
    {.05f, {{{1, 0, {}, 2, 0, 0}, {0, 0, {}, 0, 0, 0}}}},
    {.05f, {{{1, 0, {}, 4, 0, 0}, {0, 0, {}, 0, 0, 0}}}},
    {.1f, {{{4, 2, {0, 1, 0}, 1, 2, 2}, {0, 0, {}, 0, 0, 0}}}},
}};
constexpr std::array<NativeFovPattern, 13> longPatterns{{
    {.15f, {{{4, 13, {.7f, 0, .15f}, 1, 2, 1}, {0, 0, {}, 0, 0, 0}}}},
    {.2f, {{{4, 5, {.8f, 0, .2f}, 1, 2, 1}, {3, 12, {.5f, 0, 0}, 0, 1, 1}}}},
    {.05f, {{{3, 5, {.7f, 0, .3f}, 6, 1, 1}, {4, 13, {.2f, 0, .5f}, 0, 6, 1}}}},
    {.05f, {{{3, 5, {.8f, 0, .2f}, 4, 3, 1}, {4, 13, {.2f, 0, .5f}, 0, 4, 1}}}},
    {.05f, {{{3, 5, {.7f, 0, .3f}, 6, 1, 1}, {0, 0, {}, 0, 0, 0}}}},
    {.15f, {{{3, 5, {.7f, 0, .3f}, 4, 2, 1}, {0, 0, {}, 0, 0, 0}}}},
    {.1f, {{{1, 0, {}, 2, 0, 0}, {3, 12, {.7f, 0, 0}, 0, 1, 1}}}},
    {.05f, {{{1, 0, {}, 1, 0, 0}, {4, 13, {.1f, 0, .7f}, 0, 6, 1}}}},
    {.1f, {{{1, 0, {}, 2, 0, 0}, {4, 13, {.1f, 0, .7f}, 0, 4, 1}}}},
    {.05f, {{{1, 0, {}, 1, 0, 0}, {0, 0, {}, 0, 0, 0}}}},
    {.05f, {{{1, 0, {}, 2, 0, 0}, {0, 0, {}, 0, 0, 0}}}},
    {.05f, {{{1, 0, {}, 4, 0, 0}, {0, 0, {}, 0, 0, 0}}}},
    {0, {{{2, 0, {}, 0, 0, 0}, {3, 12, {}, 4, 3, 1}}}},
}};

bool finite(glm::vec3 value) {
    return std::isfinite(value.x) && std::isfinite(value.y) &&
           std::isfinite(value.z);
}

struct NativeSetup {
    int flags = 0;
    int shift = 0;
    bool reverse = false;
};

NativeSetup nativeSetup(const BattleWazaNativeCameraInput& input) {
    NativeSetup result;
    result.reverse = input.ownerSignedByte76 < 0 &&
        (!input.sequenceFlags || !(*input.sequenceFlags & 0x80u));
    result.flags = input.sequenceFlags ? 0 : 4;
    if (input.sequenceFlags) {
        const auto flags = *input.sequenceFlags;
        if (flags & 0x200000u) result.flags |= 2;
        else if (flags & 0x200u) result.flags |= 4;
        else if (flags & 0x400000u)
            result.flags |= input.modelPositionZ < 0 ? 4 : 8;
        if (flags & 0x400u) result.flags |= 0x20;
        else if (flags & 0x800u) result.flags |= 0x40;
        else if (flags & 0x1000u) result.flags |= 0x80;
    }
    if (input.ownerByte75 == 0) {
        if (input.trainerPokemonCount == 1)
            result.flags = (result.flags & ~0x1F) | 0x10;
        else if (input.trainerPokemonCount > 1)
            result.flags = (result.flags & ~0x1F) | 1;
        result.shift = 1;
    }
    return result;
}

void validateNativeInput(const BattleWazaNativeCameraInput& input) {
    const auto& descriptor = input.cameraTemplate;
    if (!finite(input.origin) || !finite(input.boundExtent) ||
        !std::isfinite(input.modelPositionZ) || !std::isfinite(input.modelYaw) ||
        !std::isfinite(input.boundMinY) || !std::isfinite(input.boundMaxY) ||
        !std::isfinite(input.sourceUnitsToWorld) ||
        input.sourceUnitsToWorld <= 0 ||
        !std::isfinite(input.sourceFramesPerSecond) ||
        input.sourceFramesPerSecond <= 0 || descriptor.index < 0 ||
        descriptor.count < 1 || descriptor.movementFrames <= 0 ||
        descriptor.movementFrames > 1000000 || input.trainerPokemonCount < 0 ||
        descriptor.markers[0] < 0 || descriptor.markers[0] > 1000000 ||
        (descriptor.count > 1 &&
         (descriptor.markers[1] < descriptor.markers[0] ||
          descriptor.markers[1] > 1000000)) ||
        (descriptor.count > 2 &&
         (descriptor.markers[2] < descriptor.markers[1] ||
          descriptor.markers[2] > 1000000)))
        throw std::invalid_argument("Invalid native camera inputs");
}

BattleWazaNativeCameraParams nativeParams(
    const BattleWazaNativeCameraInput& input, int flags) {
    if (input.sourceParams) return *input.sourceParams;
    BattleWazaNativeCameraParams p;
    const int classifier = input.classifier;
    const float sizeScale = classifier == -2 || classifier == -1 ? 1.1f :
        classifier == 1 ? 1.25f : classifier == 2 ? 1.3f :
        classifier == 3 ? 1.5f : 1.2f;
    const float distanceScale = classifier == -2 || classifier == -1 ? .875f :
        classifier == 1 ? 1.4f : classifier == 2 ? 1.8f :
        classifier == 3 ? 3.0f : 1.0f;
    if (flags & 1) { p.minYaw = 0; p.maxYaw = .5237035155296326f; }
    else if (flags & 2) { p.minYaw = .3141592741012573f; p.maxYaw = .6283185482025146f; }
    else if (flags & 4) {
        p.minYaw = classifier > 0 ? .3141592741012573f : .6283185482025146f;
        p.maxYaw = classifier > 0 ? .6283185482025146f : .9424778819084167f;
    } else if (flags & 8) {
        p.minYaw = classifier > 0 ? .6283185482025146f : .9424778819084167f;
        p.maxYaw = classifier > 0 ? .9424778819084167f : 1.2566370964050293f;
    } else if (flags & 0x10) {
        p.minYaw = 1.2566370964050293f;
        p.maxYaw = 1.5707963705062866f;
    } else {
        p.minYaw = .3141592741012573f;
        p.maxYaw = classifier > 0 ? .9424778819084167f : 1.0995573997497559f;
    }
    float dmin = 20.0f, dmax = 60.0f, upper = 20.0f;
    if (flags & 0x20) { dmin = 25.0f; dmax = 35.0f; upper = 8.0f; }
    else if (flags & 0x40) { dmin = 35.0f; dmax = 50.0f; upper = 11.0f; }
    else if (flags & 0x80) { dmin = 50.0f; dmax = 60.0f; upper = 20.0f; }
    p.minHeight = input.boundMinY;
    p.maxHeight = input.boundMaxY;
    if (p.minHeight < 6.0f) {
        p.minHeight = 6.0f;
        if (p.maxHeight < 6.0f) p.maxHeight = 9.0f;
    }
    if (p.maxHeight > upper) {
        p.maxHeight = upper;
        if (p.minHeight > upper) p.minHeight = .8f * upper;
    }
    const auto extent = input.boundExtent;
    const float magnitude = std::sqrt(
        extent.x * extent.x + extent.y * extent.y + extent.z * extent.z);
    p.sizeEstimate = (.5773502588272095f * magnitude) * sizeScale;
    p.verticalSize = extent.y * sizeScale;
    p.baseYaw = input.modelYaw;
    p.minDistance = std::clamp(dmin * distanceScale, 20.0f, 48.0f);
    p.maxDistance = std::clamp(dmax * distanceScale, 40.0f, 60.0f);
    return p;
}

void validateNativeParams(const BattleWazaNativeCameraParams& p) {
    const std::array<float, 9> values{p.sizeEstimate, p.verticalSize,
        p.minYaw, p.maxYaw, p.baseYaw, p.minHeight, p.maxHeight,
        p.minDistance, p.maxDistance};
    if (!std::all_of(values.begin(), values.end(),
                     [](float value) { return std::isfinite(value); }) ||
        p.sizeEstimate < 0 || p.verticalSize < 0 ||
        p.maxYaw < p.minYaw || p.maxHeight < p.minHeight ||
        p.minDistance <= 0 || p.maxDistance < p.minDistance)
        throw std::invalid_argument("Invalid native camera parameters");
}

float nativeRange(float lo, float hi, BattleWazaCameraRandom& random) {
    return std::fma(hi - lo, random.nextFloat(), lo);
}

float nativeYaw(const BattleWazaNativeCameraParams& p, bool reverse,
                BattleWazaCameraRandom& random) {
    const float draw = random.nextFloat();
    const float span = p.maxYaw - p.minYaw;
    return reverse ? -std::fma(span, draw, -(p.baseYaw - p.minYaw)) :
                     std::fma(span, draw, p.baseYaw + p.minYaw);
}

float nativeRadiusLength(float radius, float height) {
    return std::sqrt(std::fma(radius, radius, height * height));
}

void nativePositionProgram(BattleWazaNativeCameraShot& shot,
    const BattleWazaNativeCameraParams& p, const BattleWazaNativeCameraInput& input,
    const NativeSetup& setup, BattleWazaCameraRandom& random) {
    const int baseFrames = input.cameraTemplate.movementFrames;
    shot.durationFrames = baseFrames << (shot.motion == 4 ? 0 : setup.shift);
    if (shot.motion == 0) {
        const bool inward = random.nextFloat() <= .7f;
        const float threshold0 = inward ? .3f : .5f;
        const float threshold1 = inward ? .65f : .75f;
        const float tier = random.nextFloat();
        if (tier >= threshold0) {
            const int roll = random.nextIndex(shot.durationFrames);
            shot.durationFrames = tier < threshold1 ?
                std::max(shot.durationFrames >> 1, roll) :
                shot.durationFrames - std::min(shot.durationFrames >> 1, roll);
        }
        const float a = nativeRange(p.minDistance, p.maxDistance, random);
        const float b = nativeRange(p.minDistance, p.maxDistance, random);
        shot.startRadius = inward ? std::max(a, b) : std::min(a, b);
        shot.endRadius = inward ? std::min(a, b) : std::max(a, b);
        shot.height = nativeRange(p.minHeight, p.maxHeight, random);
        shot.startYaw = shot.endYaw = nativeYaw(p, setup.reverse, random);
        shot.eyeStartSource = {
            std::sin(shot.startYaw) * shot.startRadius, shot.height,
            std::cos(shot.startYaw) * shot.startRadius};
        const float radiusRatio = shot.endRadius / shot.startRadius;
        shot.eyeEndSource = {
            shot.eyeStartSource.x * radiusRatio, shot.height,
            shot.eyeStartSource.z * radiusRatio};
        const float middle = .5f * (shot.startRadius + shot.endRadius);
        shot.fovDistances = {
            nativeRadiusLength(shot.startRadius, shot.height),
            nativeRadiusLength(middle, shot.height),
            nativeRadiusLength(shot.endRadius, shot.height)};
    } else if (shot.motion == 1) {
        const float span = std::fma(10.0f, random.nextFloat(), 25.0f);
        shot.height = std::fma(9.0f, random.nextFloat(), 1.0f);
        shot.startRadius = shot.endRadius =
            std::fma(30.0f, random.nextFloat(), 20.0f);
        const float side = setup.reverse ? 1.0f : -1.0f;
        shot.startXOffset = side * 10.0f;
        shot.endXOffset = side * (10.0f + span);
        shot.eyeStartSource = {shot.startXOffset, shot.height, shot.startRadius};
        shot.eyeEndSource = {shot.endXOffset, shot.height, shot.endRadius};
        const float a2 = std::fma(span, span, shot.height * shot.height);
        const float first = std::sqrt(a2);
        const float last = std::sqrt(
            std::fma(shot.startRadius, shot.startRadius, a2));
        shot.fovDistances = {first, .5f * (first + last), last};
    } else if (shot.motion == 2 || shot.motion == 3) {
        shot.startRadius = shot.endRadius =
            nativeRange(p.minDistance, p.maxDistance, random);
        shot.height = nativeRange(p.minHeight, p.maxHeight, random);
        const float a = nativeYaw(p, setup.reverse, random);
        const float b = shot.motion == 2 ? nativeYaw(p, setup.reverse, random) : a;
        shot.startYaw = std::min(a, b);
        shot.endYaw = std::max(a, b);
        shot.fovDistances.fill(nativeRadiusLength(shot.startRadius, shot.height));
    } else if (shot.motion == 4) {
        shot.startRadius = shot.endRadius = 110.0f;
        shot.height = 25.0f;
        shot.startYaw = shot.endYaw = setup.reverse ?
            p.baseYaw - .4712389409542084f : p.baseYaw + .4712389409542084f;
        shot.fovDistances.fill(std::sqrt(12725.0f));
    } else if (shot.motion == 5) {
        const float scale = input.classifier == -2 || input.classifier == -1 ? .875f :
            input.classifier == 1 ? 1.4f : input.classifier == 2 ? 1.8f :
            input.classifier == 3 ? 3.0f : 1.0f;
        shot.startRadius = shot.endRadius = 50.0f * scale;
        shot.height = nativeRange(p.minHeight, p.maxHeight, random);
        shot.startYaw = shot.endYaw = setup.reverse ?
            p.baseYaw - .7853981852531433f : p.baseYaw + .7853981852531433f;
        shot.fovDistances.fill(nativeRadiusLength(shot.startRadius, shot.height));
    }
}

int nativeDurationChoice(const NativeFovSection& section, int phaseFrames,
                         BattleWazaCameraRandom& random) {
    const int mask = section.durationMask;
    if (mask == 1 || mask == 2 || mask == 4 || mask == 8)
        return std::min(phaseFrames, mask == 1 ? 12 : mask == 2 ? 20 :
                                      mask == 4 ? 45 : phaseFrames);
    if (mask != 3 && mask != 5 && mask != 6 && mask != 7 &&
        mask != 9 && mask != 10 && mask != 11 && mask != 12 &&
        mask != 13 && mask != 14 && mask != 15)
        return phaseFrames;
    const float draw = random.nextFloat();
    const auto& t = section.thresholds;
    if ((mask == 3 || mask == 5 || mask == 7 || mask == 9 ||
         mask == 11 || mask == 13 || mask == 15) && draw < t[0])
        return std::min(phaseFrames, 12);
    if ((mask == 6 || mask == 7 || mask == 10 || mask == 11 ||
         mask == 14 || mask == 15) && draw < t[1])
        return std::min(phaseFrames, mask == 14 || mask == 15 ? 12 : 20);
    if ((mask == 12 || mask == 13 || mask == 14 || mask == 15) &&
        draw < t[2])
        return std::min(phaseFrames, mask == 14 || mask == 15 ? 20 : 45);
    return std::min(phaseFrames,
        mask == 3 ? 20 : mask == 5 || mask == 6 || mask == 7 ? 45 :
        phaseFrames);
}

std::pair<float, float> nativeMixInterval(
    int flags, std::pair<float, float> previous) {
    auto [lo, hi] = previous;
    bool first = false, second = false;
    if (flags & 1) { lo = 0; hi = .2f; first = true; }
    if (flags & 2) {
        if (!first) lo = .35f;
        hi = .6f;
        second = true;
    }
    if (flags & 4) {
        if (!second) lo = .75f;
        hi = 1.0f;
    }
    return {lo, hi};
}

float nativeFov(const BattleWazaNativeCameraParams& p, float radius,
                std::pair<float, float> mix, BattleWazaCameraRandom& random) {
    const float span = std::max(.75f * p.sizeEstimate, p.verticalSize);
    // Round the angle to float after the double-precision calculation.
    // atan2f can round differently across standard libraries.
    const auto angle = [radius](float extent) {
        return static_cast<float>(std::atan2(static_cast<double>(extent),
                                             static_cast<double>(radius)));
    };
    const float low = std::clamp(57.295780181884766f *
        (2.0f * angle(.5f * span)), 15.0f, 85.0f);
    const float high = std::clamp(57.295780181884766f *
        (2.0f * angle(2.0f * span)), 15.0f, 85.0f);
    const float blend = nativeRange(mix.first, mix.second, random);
    return std::fma(blend, high - low, low);
}

const NativeFovPattern& nativeSelectPattern(
    BattleWazaNativeCameraShot& shot, int templateIndex, int flags,
    BattleWazaCameraRandom& random) {
    const float draw = random.nextFloat();
    shot.longFovTable = templateIndex == 8 || templateIndex == 9;
    const NativeFovPattern* records = shot.longFovTable ?
        longPatterns.data() : shortPatterns.data();
    const int count = shot.longFovTable ?
        static_cast<int>(longPatterns.size()) :
        static_cast<int>(shortPatterns.size());
    if (flags & 0x20) shot.fovPattern = shot.longFovTable ? 9 : 4;
    else if (flags & 0x40) shot.fovPattern = shot.longFovTable ? 10 : 5;
    else if (flags & 0x80) shot.fovPattern = shot.longFovTable ? 11 : 6;
    else {
        float cumulative = 0.0f;
        for (int index = 0; index < count; ++index) {
            cumulative += records[index].weight;
            if (draw < cumulative) {
                shot.fovPattern = index;
                break;
            }
        }
        if (shot.fovPattern < 0)
            shot.fovPattern = random.nextIndex(count);
    }
    return records[shot.fovPattern];
}

void nativeFovProgram(BattleWazaNativeCameraShot& shot,
    const BattleWazaNativeCameraParams& p, const BattleWazaNativeCameraInput& input,
    const NativeSetup& setup, BattleWazaCameraRandom& random) {
    const auto& descriptor = input.cameraTemplate;
    shot.initialTimerFrame = descriptor.markers[0] << setup.shift;
    const bool constant = shot.motion == 0 || shot.motion == 4 || shot.motion == 5;
    const NativeFovPattern* pattern = nullptr;
    int mixFlags = 0;
    if (constant)
        mixFlags = setup.flags & 0x20 ? 1 : setup.flags & 0x80 ? 4 : 2;
    else {
        pattern = &nativeSelectPattern(
            shot, descriptor.index, setup.flags, random);
        mixFlags = pattern->sections[0].initialMixFlags;
    }
    auto mix = nativeMixInterval(mixFlags, {0.0f, 1.0f});
    float value = nativeFov(p, shot.fovDistances[0], mix, random);
    shot.initialFov = value;
    shot.fovKeys.fill({value, value, shot.initialTimerFrame,
                       shot.initialTimerFrame});
    if (constant || descriptor.count <= 2) return;
    int previous = descriptor.markers[0];
    for (int index = 0; index < 2; ++index) {
        const int next = descriptor.markers[index + 1];
        const auto& section = pattern->sections[index];
        auto& key = shot.fovKeys[index];
        if (previous == next) {
            key = {value, value, previous << setup.shift,
                   previous << setup.shift};
        } else if (section.mode == 3 || section.mode == 4) {
            const int duration = nativeDurationChoice(
                section, next - previous, random);
            mix = nativeMixInterval(section.endMixFlags, mix);
            const float endValue = nativeFov(
                p, shot.fovDistances[index + 1], mix, random);
            const int start = section.timingMode == 2 ?
                next - duration : previous;
            const int end = section.timingMode == 2 ?
                next : previous + duration;
            key = {value, endValue, start << setup.shift,
                   end << setup.shift};
            value = endValue;
        } else {
            key = {value, value, previous << setup.shift,
                   next << setup.shift};
        }
        previous = next;
    }
}

glm::vec3 interpolateOffset(glm::vec3 from, glm::vec3 to, double fraction) {
    return {
        static_cast<float>(static_cast<double>(from.x) +
                           (static_cast<double>(to.x) - from.x) * fraction),
        static_cast<float>(static_cast<double>(from.y) +
                           (static_cast<double>(to.y) - from.y) * fraction),
        static_cast<float>(static_cast<double>(from.z) +
                           (static_cast<double>(to.z) - from.z) * fraction),
    };
}

glm::vec3 polar(float yaw, float distance, float height) {
    return {std::sin(yaw) * distance * units, height * units,
            std::cos(yaw) * distance * units};
}

float sourceRandom(std::uint32_t& state) {
    return battleIdleRandom(state);
}

float sourceFov(float sourceSpan, float range, int flags, std::uint32_t& state) {
    const float low = std::clamp(
        2.0f * std::atan2(.5f * sourceSpan, range) * radiansToDegrees,
        15.0f, 85.0f);
    const float high = std::clamp(
        2.0f * std::atan2(2.0f * sourceSpan, range) * radiansToDegrees,
        15.0f, 85.0f);
    float lower = 0.0f, upper = 1.0f;
    bool first = false, second = false;
    if (flags & 1) { upper = .2f; first = true; }
    if (flags & 2) {
        if (!first) lower = .35f;
        upper = .6f;
        second = true;
    }
    if (flags & 4) {
        if (!second) lower = .75f;
        upper = 1.0f;
    }
    return low + (high - low) * (lower + (upper - lower) * sourceRandom(state));
}

int chooseFovPattern(std::uint32_t flags, std::uint32_t& state) {
    const float selection = sourceRandom(state);
    if (flags & 0x00001000u) return 6;
    if (flags & 0x00000800u) return 5;
    if (flags & 0x00000400u) return 4;
    float cumulative = 0.0f;
    for (int index = 0; index < static_cast<int>(fovWeights.size()); ++index) {
        cumulative += fovWeights[index];
        if (selection < cumulative) return index;
    }
    return static_cast<int>(fovWeights.size()) - 1;
}

} // namespace

void BattleWazaCameraRandom::reset(std::uint32_t seed) {
    state = seed;
    previousMotion = -1;
    drawCount = 0;
}

float BattleWazaCameraRandom::nextFloat() {
    state = state * 0x343FDu + 0x269EC3u;
    ++drawCount;
    return static_cast<float>(state >> 16) * (1.0f / 65536.0f);
}

int BattleWazaCameraRandom::nextIndex(int count) {
    if (count <= 0)
        throw std::invalid_argument("Camera random index count must be positive");
    const auto first = static_cast<std::uint32_t>(nextFloat() * 65536.0f);
    const auto second = static_cast<std::uint32_t>(nextFloat() * 65536.0f);
    return static_cast<int>(((second << 16) | first) %
                            static_cast<std::uint32_t>(count));
}

int BattleWazaCameraRandom::selectMotion(
    std::uint32_t flags, std::uint16_t modelId) {
    if (modelId == 0x13Au) return 4;
    if (flags & 1u) return 5;

    constexpr std::array<std::pair<std::uint32_t, int>, 4> choices{{
        {0x08u, 3}, {0x10u, 0}, {0x20u, 1}, {0x40u, 2}}};
    std::array<int, 4> enabled{};
    int count = 0;
    for (const auto& [bit, motion] : choices)
        if (flags & bit) enabled[count++] = motion;
    if (count == 0)
        for (const auto& [bit, motion] : choices) enabled[count++] = motion;
    if (count == 1) return previousMotion = enabled[0];

    const float interval = 1.0f / static_cast<float>(count);
    for (;;) {
        const float draw = nextFloat();
        float limit = interval;
        for (int index = 0; index < count; ++index) {
            if (draw < limit && enabled[index] != previousMotion)
                return previousMotion = enabled[index];
            limit += interval;
        }
    }
}

void BattleWazaTargetFollow::reset(glm::vec3 initial) {
    if (!finite(initial))
        throw std::invalid_argument("Camera target offset must be finite");
    current = start = end = initial;
    elapsedSeconds = durationSeconds = 0.0;
}

void BattleWazaTargetFollow::retarget(
    glm::vec3 target, double newDurationSeconds) {
    if (!finite(target) || !std::isfinite(newDurationSeconds) ||
        newDurationSeconds < 0.0)
        throw std::invalid_argument("Camera target or tween duration is invalid");
    start = current;
    end = target;
    elapsedSeconds = 0.0;
    durationSeconds = newDurationSeconds;
    if (durationSeconds == 0.0) current = end;
}

void BattleWazaTargetFollow::advance(double deltaSeconds) {
    if (!std::isfinite(deltaSeconds) || deltaSeconds < 0.0)
        throw std::invalid_argument("Camera target time step is invalid");
    const double remaining = durationSeconds - elapsedSeconds;
    elapsedSeconds = deltaSeconds >= remaining ? durationSeconds :
                     elapsedSeconds + deltaSeconds;
    current = sample();
}

glm::vec3 BattleWazaTargetFollow::sample(double extraSeconds) const {
    if (!std::isfinite(extraSeconds) || extraSeconds < 0.0)
        throw std::invalid_argument("Camera target sample time is invalid");
    if (durationSeconds == 0.0 ||
        extraSeconds >= durationSeconds - elapsedSeconds)
        return end;
    return interpolateOffset(start, end,
                             (elapsedSeconds + extraSeconds) / durationSeconds);
}

BattleWazaNativeCameraShot makeBattleWazaNativeCameraShotForMotion(
    const BattleWazaNativeCameraInput& input, int motion,
    BattleWazaCameraRandom& random) {
    validateNativeInput(input);
    if (motion < 0 || motion > 5)
        throw std::invalid_argument("Invalid native camera motion");
    const auto setup = nativeSetup(input);
    const auto params = nativeParams(input, setup.flags);
    validateNativeParams(params);
    BattleWazaNativeCameraShot shot;
    shot.origin = input.origin;
    shot.sourceUnitsToWorld = input.sourceUnitsToWorld;
    shot.sourceFramesPerSecond = input.sourceFramesPerSecond;
    shot.motion = motion;
    nativePositionProgram(shot, params, input, setup, random);
    nativeFovProgram(shot, params, input, setup, random);
    return shot;
}

BattleWazaNativeCameraShot makeBattleWazaNativeCameraShot(
    const BattleWazaNativeCameraInput& input, BattleWazaCameraRandom& random) {
    validateNativeInput(input);
    const auto setup = nativeSetup(input);
    validateNativeParams(nativeParams(input, setup.flags));
    const int motion = random.selectMotion(
        input.sequenceFlags.value_or(0), input.modelId);
    return makeBattleWazaNativeCameraShotForMotion(input, motion, random);
}

engine::camera::BattleCameraPose sampleBattleWazaNativeCameraShot(
    const BattleWazaNativeCameraShot& shot, double elapsedSeconds,
    glm::vec3 focus, float aspectRatio) {
    return sampleBattleWazaNativeCameraShot(
        shot, elapsedSeconds, elapsedSeconds, focus, aspectRatio);
}

engine::camera::BattleCameraPose sampleBattleWazaNativeCameraShot(
    const BattleWazaNativeCameraShot& shot, double eyeElapsedSeconds,
    double fovElapsedSeconds, glm::vec3 focus, float aspectRatio) {
    if (!std::isfinite(eyeElapsedSeconds) || eyeElapsedSeconds < 0 ||
        !std::isfinite(fovElapsedSeconds) || fovElapsedSeconds < 0 ||
        !finite(focus) || !std::isfinite(aspectRatio) || aspectRatio <= 0)
        throw std::invalid_argument("Invalid native camera sample");
    const float progress = static_cast<float>(std::clamp(
        eyeElapsedSeconds * shot.sourceFramesPerSecond / shot.durationFrames,
        0.0, 1.0));
    const float radius = shot.startRadius;
    const float yaw = shot.motion == 2 ?
        std::lerp(shot.startYaw, shot.endYaw, progress) : shot.startYaw;
    const float scale = shot.sourceUnitsToWorld;
    engine::camera::BattleCameraPose pose;
    const glm::vec3 eyeSource = shot.motion == 0 || shot.motion == 1 ?
        glm::mix(shot.eyeStartSource, shot.eyeEndSource, progress) :
        glm::vec3{std::sin(yaw) * radius, shot.height,
                  std::cos(yaw) * radius};
    pose.position = shot.origin + eyeSource * scale;
    const double frame = shot.initialTimerFrame +
                         fovElapsedSeconds * shot.sourceFramesPerSecond;
    float fov = shot.initialFov;
    for (const auto& key : shot.fovKeys) {
        if (frame <= key.startFrame) {
            fov = key.start;
            break;
        }
        if (frame <= key.endFrame) {
            const float fraction = static_cast<float>(
                (frame - key.startFrame) /
                (key.endFrame - key.startFrame));
            fov = std::fma(key.end - key.start, fraction, key.start);
            break;
        }
        fov = key.end;
    }
    pose.verticalFovDegrees = fov;
    pose.aspectRatio = aspectRatio;
    pose.nearPlane = .01f;
    pose.farPlane = 3276.8f;
    return aimBattleIdlePose(pose, focus);
}

BattleWazaCameraSequence battleWazaCameraVariant(
    BattleWazaCameraSequence source, int turn) {
    if (turn <= 1) return source;
    // The captured first-turn seed pins our retail reference. Later turns
    // advance the same LCG and select among the modes permitted by the WZX
    // flags, so repeated uses do not replay the one captured camera path.
    for (int index = 1; index < turn; ++index)
        for (int draw = 0; draw < 7; ++draw) sourceRandom(source.randomState);
    std::array<int, 4> options{};
    int count = 0;
    if (source.flags & 0x08u) options[count++] = 3;
    if (source.flags & 0x10u) options[count++] = 0;
    if (source.flags & 0x20u) options[count++] = 1;
    if (source.flags & 0x40u) options[count++] = 2;
    if (count > 0)
        source.motion = options[std::min(count - 1,
            static_cast<int>(sourceRandom(source.randomState) * count))];
    source.fovPattern = -1;
    return source;
}

BattleWazaCameraShot makeBattleWazaCameraShot(
    const BattleWazaCameraSequence& sequence, glm::vec3 root, float actorYaw,
    float sourceHeightMax, float sourceSpan, bool reverse) {
    BattleWazaCameraShot shot;
    shot.root = root;
    shot.motion = sequence.motion;
    shot.durationTicks = std::max(1, sequence.durationTicks);
    shot.fovTransitionTicks = sequence.fovTransitionTicks;
    const bool nearBand = (sequence.flags & 0x00200000u) != 0;
    const float rotationMin = .31415927f;
    const float rotationMax = nearBand ? .62831855f : 1.09955740f;
    const float distanceMin = sequence.flags & 0x00001000u ? 43.75f :
                              sequence.flags & 0x00000800u ? 30.625f : 20.0f;
    const float distanceMax = sequence.flags & 0x00001000u ? 52.5f :
                              sequence.flags & 0x00000800u ? 43.75f : 52.5f;
    auto random = sequence.randomState;
    const float distance = distanceMin +
        (distanceMax - distanceMin) * sourceRandom(random);
    const float height = 6.0f +
        (sourceHeightMax / units - 6.0f) * sourceRandom(random);
    auto angle = [&] {
        const float spread = rotationMin +
            (rotationMax - rotationMin) * sourceRandom(random);
        return actorYaw + (reverse ? -spread : spread);
    };
    shot.distance = distance;
    shot.height = height;
    shot.yawStart = angle();
    shot.yawEnd = shot.motion == 2 ? angle() : shot.yawStart;
    if (shot.yawStart > shot.yawEnd)
        std::swap(shot.yawStart, shot.yawEnd);
    shot.eyeStart = root + polar(shot.yawStart, distance, height);
    shot.eyeEnd = root + polar(shot.yawEnd, distance, height);
    const float fovRange = shot.motion == 2 ?
        std::hypot(distance, height) :
        std::sqrt(distance * distance + height * height +
                  (shot.yawStart - actorYaw) * (shot.yawStart - actorYaw));
    const int selectedPattern = chooseFovPattern(sequence.flags, random);
    shot.fovPattern = sequence.fovPattern >= 0 ? sequence.fovPattern : selectedPattern;
    shot.fovStart = sourceFov(sourceSpan / units, fovRange,
                              fovInitialFlags[shot.fovPattern], random);
    shot.fovEnd = shot.fovStart;
    if (shot.fovPattern == 1 && shot.fovTransitionTicks > 0) {
        sourceRandom(random); // Source pattern 1's duration choice.
        shot.fovEnd = sourceFov(sourceSpan / units, fovRange, 2, random);
    }
    return shot;
}

engine::camera::BattleCameraPose sampleBattleWazaCameraShot(
    const BattleWazaCameraShot& shot, int elapsedTicks, glm::vec3 focus,
    float aspectRatio) {
    const float progress = std::clamp(
        static_cast<float>(elapsedTicks) / shot.durationTicks, 0.0f, 1.0f);
    engine::camera::BattleCameraPose pose;
    if (shot.motion == 2) {
        pose.position = shot.root + polar(
            std::lerp(shot.yawStart, shot.yawEnd, progress),
            shot.distance, shot.height);
    } else {
        pose.position = glm::mix(shot.eyeStart, shot.eyeEnd, progress);
    }
    pose.aspectRatio = aspectRatio;
    pose.verticalFovDegrees = shot.fovTransitionTicks > 0 ?
        std::lerp(shot.fovStart, shot.fovEnd,
            std::clamp(static_cast<float>(elapsedTicks) /
                shot.fovTransitionTicks, 0.0f, 1.0f)) : shot.fovStart;
    pose.nearPlane = .01f;
    pose.farPlane = 3276.8f;
    return aimBattleIdlePose(pose, focus);
}

} // namespace cyberpunk::battle::presentation
