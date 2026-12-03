#pragma once

#include "../common_native/screen_geometry.h"
#include "../common_native/time_types.h"

#include <cstdint>

namespace pipeline_contract {

enum class UserAimIntentPurpose : unsigned char {
    AcquireTarget,
    CorrectCurrentTarget,
    HandoverTarget,
};

// A receipt of already delivered assistance, not manual intent or a target
// lease. Its deadline is the existing visual-output deadline, never renewed
// by publication. Used only to rank currently visible eligible candidates.
struct AimExecutionFeedback {
    std::uint64_t selector_generation = 0;
    common_native::Vec2f source_point_px;
    double valid_until_seconds = 0;
};

struct UserAimIntent {
    AimExecutionFeedback execution;
    std::uint64_t intent_id = 0;
    common_native::TimeSeconds timestamp;
    bool valid = false;
    float strength = 0.0f;
    bool has_point = false;
    common_native::Vec2f point_px;
    bool has_direction = false;
    common_native::Vec2f direction;
    bool aiming = false;
    std::uint64_t directed_pickup_epoch = 0;  // Held physical LT, gamepad only.
    // Gamepad source semantics, not a user setting. Allows current visual
    // geometry to distinguish leaving a body from correcting inside it.
    bool independent_axes = false;
    // Controller gesture purpose remains axis-owned. The selector may qualify
    // an outward gamepad transfer using current body geometry without changing
    // the controller's per-axis correction or manual authority.
    UserAimIntentPurpose purpose = UserAimIntentPurpose::AcquireTarget;
};

}  // namespace pipeline_contract
