#pragma once
#include "pipeline_contract/scene_motion.h"

#include "controller_tick_context.h"

#include "../pipeline_contract/target_snapshot.h"

#include <cstdint>
#include <vector>

namespace controller_native {

struct ControllerVisionSnapshot {
    pipeline_contract::SceneMotionX scene_motion{};
    std::uint64_t motion_cue_id = 0;
    pipeline_contract::Vec2f motion_cue_px{};
    bool frame_updated = false;
    bool selector_identity_protocol = false;
    NativeControllerVisionState state;
    pipeline_contract::UserAimIntent user_intent;
    std::vector<pipeline_contract::VisionCandidateSnapshot> candidates;
    std::uint64_t selected_observation_id = 0;
    std::uint64_t selector_target_generation = 0;
    bool selector_target_changed = false;
    bool selector_range_transfer = false;
    std::uint64_t directed_pickup_epoch = 0;
    bool enemy_cue_current = false;
    bool enemy_identity_confirmed = false;
    std::uint64_t frame_id = 0;
    double capture_time_seconds = 0.0;
    double ready_time_seconds = 0.0;
    std::uint32_t rejected_friendly_count = 0;
    std::uint32_t rejected_low_reliability_count = 0;
};

}  // namespace controller_native
