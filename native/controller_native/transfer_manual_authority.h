#pragma once

#include "controller_vision_snapshot.h"
#include "pipeline_contract/intent_state.h"
#include "pipeline_contract/target_plan.h"
#include <algorithm>

namespace controller_native {
// Re-evaluate current manual direction against the already accepted capture.
// No inferred aim point or secondary election. The arbiter owns the granted
// gesture's lifetime; this helper only supplies current qualifying evidence.
inline pipeline_contract::Vec2f transfer_manual_authority(
    const ControllerVisionSnapshot& snapshot,
    const pipeline_contract::TargetPlan& plan,
    const pipeline_contract::IntentState& intent) noexcept {
    using namespace pipeline_contract;
    Vec2f authority{};
    if (!intent.independent_right_axes || plan.mode != ControlMode::BodyLockFollow ||
        !plan.target_id || plan.observation_gap || plan.cue_continuation ||
        !snapshot.selector_identity_protocol || !snapshot.frame_id ||
        snapshot.frame_id != plan.source_frame_id ||
        snapshot.selector_target_generation != plan.selector_target_generation)
        return authority;
    const float cx = snapshot.state.screen_center_x, cy = snapshot.state.screen_center_y;
    for (const auto& candidate : snapshot.candidates) {
        if (!candidate.handover_candidate || !candidate.valid) continue;
        const auto& box = candidate.body_box_px;
        // A region containing the reticle supplies no outward direction on
        // that axis. This also avoids making an anatomical point for B.
        const float x = std::clamp(cx, box.x, box.x + box.w) - cx;
        const float y = cy - std::clamp(cy, box.y, box.y + box.h);
        if (x * intent.filtered_right.x + y * intent.filtered_right.y <= 0.f) continue;
        if (x * intent.filtered_right.x > 0.f) authority.x = intent.right_x.activity;
        if (y * intent.filtered_right.y > 0.f) authority.y = intent.right_y.activity;
        if (authority.x >= intent.right_x.activity && authority.y >= intent.right_y.activity) break;
    }
    return authority;
}
} // namespace controller_native
