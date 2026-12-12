#pragma once
#include <algorithm>
#include <cmath>

namespace vision_native {
// Cue pixels are an anchor above the anatomical point, never its aim region.
inline bool cue_aim_is_below_marker(float aim_y, float cue_y, float cue_size) noexcept {
    return std::isfinite(aim_y) && std::isfinite(cue_y) &&
        std::isfinite(cue_size) && cue_size >= 0 && aim_y > cue_y + cue_size * .5f;
}

// World-space UI cues (e.g. Deadlock) scale with 3D distance while screen-fixed
// HUD cues (e.g. COD) remain nearly constant. A 12% relative deadband ignores
// single-frame antialiasing / shape jitter so fixed-size HUD markers stay 1.0x.
inline float cue_distance_scale(float current_cue_size, float reference_cue_size) noexcept {
    if (!std::isfinite(current_cue_size) || !std::isfinite(reference_cue_size) ||
        current_cue_size < 4.f || reference_cue_size < 4.f) return 1.f;
    const float ratio = current_cue_size / reference_cue_size;
    if (std::abs(ratio - 1.f) <= .12f) return 1.f;
    return std::clamp(ratio, .55f, 1.85f);
}

// Shape coherence is body evidence, independent of the marker's current gap.
// Normal uniform scale remains person-owned. Disproportionate truncation or
// inflation cannot redefine anatomy. Use the calibrated shape, not the last
// fragment, so small successive cuts do not train a new complete-body shape.
inline bool coherent_person_extent(float width, float height,
    float calibrated_width, float calibrated_height) noexcept {
    if(!std::isfinite(width) || !std::isfinite(height) ||
        !std::isfinite(calibrated_width) || !std::isfinite(calibrated_height) ||
        width<=0 || height<=0 || calibrated_width<=0 || calibrated_height<=0) return false;
    const float horizontal=width/calibrated_width,vertical=height/calibrated_height;
    return horizontal<=vertical*1.10f && vertical<=horizontal*1.10f;
}

// Turning from frontal to side-profile narrows horizontal width while keeping
// full upright height intact (unlike vertical occlusion/truncation, which
// shortens height). Allow refreshing lateral cue offset on genuine side turns.
inline bool side_turned_person_extent(float width, float height,
    float calibrated_width, float calibrated_height) noexcept {
    if(!std::isfinite(width) || !std::isfinite(height) ||
        !std::isfinite(calibrated_width) || !std::isfinite(calibrated_height) ||
        width < 12.f || height <= 0 || calibrated_width <= 0 || calibrated_height <= 0) return false;
    if(coherent_person_extent(width, height, calibrated_width, calibrated_height)) return true;
    const float horizontal = width / calibrated_width;
    const float vertical = height / calibrated_height;
    return vertical >= .90f && vertical <= 1.10f &&
        horizontal >= .55f && horizontal <= 1.00f &&
        height >= 1.35f * width;
}
}
