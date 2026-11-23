#pragma once
#include <cstdint>

namespace pipeline_contract {
// Horizontal component of a fitted similarity transform in full ROI pixels,
// relative to the screen center. Only the indicated capture pair is valid.
struct SceneMotionX {
    std::uint64_t previous_frame = 0;
    float scale_delta = 0.f;
    float cross_axis = 0.f;
    float translation = 0.f;
};
}
