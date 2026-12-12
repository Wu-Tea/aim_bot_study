#pragma once
#include "pipeline_contract/user_aim_intent.h"
#include "pipeline_contract/target_plan.h"
#include "controller_native/output_diagnostics.h"
#include <cmath>

namespace runtime_app {
// Publication receipt, final arbitration and the existing source deadline are
// the owners of validity. No last-target cache or renewed hold interval here.
inline pipeline_contract::AimExecutionFeedback selection_execution_feedback(
    const pipeline_contract::TargetPlan& plan,
    const controller_native::NativeControllerOutputComponents& output,
    bool delivered_current_visual, double sent_seconds, double visual_deadline) noexcept {
    const auto ai=output.ai_correction_stick;
    if(!delivered_current_visual || !plan.target_id || !plan.selector_target_generation ||
        plan.mode==pipeline_contract::ControlMode::Manual || plan.manual_exit_requested ||
        !std::isfinite(sent_seconds) || !std::isfinite(visual_deadline) || sent_seconds>visual_deadline ||
        !std::isfinite(ai.x) || !std::isfinite(ai.y) || (ai.x==0 && ai.y==0)) return {};
    return {plan.selector_target_generation,{plan.source_aim_px.x,plan.source_aim_px.y},visual_deadline};
}
}
