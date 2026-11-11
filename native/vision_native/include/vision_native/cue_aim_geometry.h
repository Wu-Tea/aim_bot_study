#pragma once
#include <cmath>

namespace vision_native {
// Cue pixels are an anchor above the anatomical point, never its aim region.
inline bool cue_aim_is_below_marker(float aim_y, float cue_y, float cue_size) noexcept {
    return std::isfinite(aim_y) && std::isfinite(cue_y) &&
        std::isfinite(cue_size) && cue_size >= 0 && aim_y > cue_y + cue_size * .5f;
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
}
