#include "target_state_reducers.h"

#include <algorithm>
#include <cmath>

namespace controller_native {
namespace {

bool valid_region(const common_native::Box2f& region) noexcept {
    return std::isfinite(region.x) && std::isfinite(region.y) &&
        std::isfinite(region.w) && std::isfinite(region.h) &&
        region.w > 1.0f && region.h > 1.0f;
}

pipeline_contract::Vec2f clamp_to_region(
    pipeline_contract::Vec2f point,
    const common_native::Box2f& region) noexcept {
    return {
        std::clamp(point.x, region.x, region.x + region.w),
        std::clamp(point.y, region.y, region.y + region.h)};
}

pipeline_contract::Vec2f normalized_in_region(
    pipeline_contract::Vec2f point,
    const common_native::Box2f& region) noexcept {
    const auto clamped = clamp_to_region(point, region);
    return {
        std::clamp((clamped.x - region.x) / region.w, 0.0f, 1.0f),
        std::clamp((clamped.y - region.y) / region.h, 0.0f, 1.0f)};
}

pipeline_contract::Vec2f point_in_region(
    pipeline_contract::Vec2f normalized,
    const common_native::Box2f& region) noexcept {
    return {
        region.x + region.w * std::clamp(normalized.x, 0.0f, 1.0f),
        region.y + region.h * std::clamp(normalized.y, 0.0f, 1.0f)};
}

float bounded_manual_axis(float value) noexcept {
    return std::isfinite(value) ? std::clamp(value, -1.0f, 1.0f) : 0.0f;
}

}  // namespace

void TargetGeometryReducer::reset() noexcept {
    state_ = {};
}

void TargetGeometryReducer::adopt(
    const pipeline_contract::VisionCandidate& candidate,
    bool cue_continuation) noexcept {
    common_native::Box2f region = candidate.aim_region_px;
    auto source = candidate.aim_region_source;
    if (!candidate.has_aim_region || !valid_region(region)) {
        region = candidate.body_box_px;
        source = pipeline_contract::AimRegionSource::BodyBoxFallback;
    }
    if (!valid_region(region) || !pipeline_contract::finite(candidate.aim_px)) {
        reset();
        state_.source_position = candidate.aim_px;
        return;
    }
    state_.source_position = clamp_to_region(candidate.aim_px, region);
    state_.aim_region = region;
    state_.available = true;
    state_.source = cue_continuation
        ? pipeline_contract::AimRegionSource::CueTranslated
        : source == pipeline_contract::AimRegionSource::None
            ? pipeline_contract::AimRegionSource::VisionGeometry
            : source;
}

void DesiredPointReducer::reset() noexcept {
    state_ = {};
    persistent_normalized_ = {};
    persistent_user_active_ = false;
    manual_exit_position_ = {};
    cue_continuation_ = false;
    approach_selected_ = false;
    boundary_seconds_x_ = 0.0f;
    boundary_seconds_y_ = 0.0f;
}

void DesiredPointReducer::adopt_geometry(
    const TargetGeometrySnapshot& geometry,
    bool cue_continuation,
    bool reset_desired_point,
    bool previous_geometry_available) noexcept {
    if (!geometry.available) {
        reset();
        return;
    }
    cue_continuation_ = cue_continuation;
    if (reset_desired_point || !previous_geometry_available) {
        state_.normalized = normalized_in_region(
            geometry.source_position, geometry.aim_region);
        state_.user_active = false;
        persistent_user_active_ = false;
        manual_exit_position_ = state_.normalized;
        approach_selected_ = false;
    } else if (!cue_continuation && !persistent_user_active_ && !approach_selected_) {
        state_.normalized = normalized_in_region(
            geometry.source_position, geometry.aim_region);
    }
    if (reset_desired_point || !previous_geometry_available ||
        (!cue_continuation && !persistent_user_active_ && !approach_selected_))
        persistent_normalized_ = state_.normalized;
    state_.position = point_in_region(state_.normalized, geometry.aim_region);
    state_.source = state_.user_active
        ? pipeline_contract::DesiredPointSource::UserCorrected
        : cue_continuation
            ? pipeline_contract::DesiredPointSource::CueCarried
            : approach_selected_
                ? pipeline_contract::DesiredPointSource::ApproachSelected
                : pipeline_contract::DesiredPointSource::VisionDefault;
}

void DesiredPointReducer::select_acquisition_point(
    const TargetGeometrySnapshot& geometry,
    pipeline_contract::Vec2f crosshair,
    float arrival_radius_px) noexcept {
    if (!geometry.available ||
        geometry.source != pipeline_contract::AimRegionSource::VisionGeometry ||
        !pipeline_contract::finite(crosshair) || state_.user_active) {
        return;
    }

    // A person box has no head/neck axis. Keep x source-owned and restrict
    // automatic travel savings to a small vertical segment near its default.
    // The selector's usual 22%-58% region makes this 40% -> 36.4% of body
    // height, not the anatomically unsupported 25% head/neck shortcut.
    // These are conservative geometric limits, not a silhouette guarantee.
    constexpr float kUpperTravelRegionRatio = 0.10f;
    constexpr float kCentralApproachHalfWidthRatio = 0.25f;
    auto point = geometry.source_position;
    const auto& region = geometry.aim_region;
    const bool central_approach = std::fabs(crosshair.x - point.x) <=
        region.w * kCentralApproachHalfWidthRatio;
    if (central_approach && crosshair.y < point.y) {
        // D selection must not manufacture arrival or erase a pending center
        // crossing. Reserve twice the existing completion radius for actual
        // approach/braking; close acquisitions keep their original point.
        const float remaining_approach = std::max(0.0f,
            point.y - crosshair.y - 2.0f * std::max(1.0f, arrival_radius_px));
        const float upper_y = std::max(
            region.y, point.y - std::min(
                region.h * kUpperTravelRegionRatio, remaining_approach));
        point.y = std::clamp(crosshair.y, upper_y, point.y);
    }
    approach_selected_ = point.y < geometry.source_position.y;
    state_.normalized = normalized_in_region(point, region);
    persistent_normalized_ = state_.normalized;
    state_.position = point_in_region(state_.normalized, region);
    state_.source = approach_selected_
        ? pipeline_contract::DesiredPointSource::ApproachSelected
        : pipeline_contract::DesiredPointSource::VisionDefault;
}

void DesiredPointReducer::reduce_manual(
    const pipeline_contract::IntentState& intent,
    const TargetGeometrySnapshot& geometry,
    pipeline_contract::Vec2f crosshair,
    float arrival_radius_px,
    bool target_present,
    bool firing_recently,
    float dt_seconds) noexcept {
    state_.manual_correction_x = false;
    state_.manual_correction_y = false;
    state_.manual_boundary_x = false;
    state_.manual_boundary_y = false;
    state_.manual_exit_requested = false;
    if (intent.independent_right_axes && geometry.available) {
        state_.normalized = normalized_in_region(geometry.source_position, geometry.aim_region);
        state_.position = geometry.source_position;
        state_.user_active = false;
        state_.source = cue_continuation_ ? pipeline_contract::DesiredPointSource::CueCarried
                                        : pipeline_contract::DesiredPointSource::VisionDefault;
        approach_selected_ = false;
    } else {
        state_.normalized = persistent_normalized_;
        state_.user_active = persistent_user_active_;
    }
    if (!pipeline_contract::permits_assist(intent.activation) || !target_present || !geometry.available) {
        if (geometry.available) state_.position = point_in_region(state_.normalized, geometry.aim_region);
        boundary_seconds_x_ = 0.0f;
        boundary_seconds_y_ = 0.0f;
        return;
    }

    const bool correct_x = intent.axis_purpose(false) == pipeline_contract::UserAimIntentPurpose::CorrectCurrentTarget;
    const bool correct_y = intent.axis_purpose(true) == pipeline_contract::UserAimIntentPurpose::CorrectCurrentTarget;
    const float manual_x = correct_x ? bounded_manual_axis(intent.filtered_right.x) : 0;
    const float manual_y = correct_y ? -bounded_manual_axis(intent.filtered_right.y) : 0;
    const float edit_x = intent.independent_right_axes
        ? (correct_x ? bounded_manual_axis(intent.right_x.manual_exit_velocity) : 0) : manual_x;
    const float edit_y = intent.independent_right_axes
        ? (correct_y ? -bounded_manual_axis(intent.right_y.manual_exit_velocity) : 0) : manual_y;
    const float traversal_seconds = std::max(
        0.040f, config_.traversal_ms / 1000.0f);
    const float step_scale = std::max(0.0f, dt_seconds) / traversal_seconds;
    const auto update_axis = [&](
        float manual,
        float source_error,
        float& normalized,
        float& boundary_seconds,
        bool& boundary) {
        if (manual == 0.0f) {
            boundary_seconds = 0.0f;
            return;
        }
        const float attempted = normalized + manual * step_scale;
        const float clamped = std::clamp(attempted, 0.0f, 1.0f);
        boundary = attempted < -0.0001f || attempted > 1.0001f;
        // Keep the original gesture travel through reversals. Only time spent
        // at its boundary can qualify an exit. Beyond the arrival tolerance,
        // a push toward the source on this axis is still closing the error.
        const bool approaching = intent.independent_right_axes &&
            std::fabs(source_error) > arrival_radius_px && manual * source_error > 0.0f;
        boundary_seconds = boundary && !approaching
            ? boundary_seconds + std::max(0.0f, dt_seconds)
            : 0.0f;
        normalized = clamped;
    };
    // Preserve the established sustained-gesture exit contract, independently
    // of the anatomical point. This cursor is only evidence for manual exit;
    // it is never published as an AI aim point or used by the motion observer.
    auto& travel = intent.independent_right_axes ? manual_exit_position_ : persistent_normalized_;
    update_axis(
        edit_x, geometry.source_position.x - crosshair.x,
        travel.x,
        boundary_seconds_x_,
        state_.manual_boundary_x);
    update_axis(
        edit_y, geometry.source_position.y - crosshair.y,
        travel.y,
        boundary_seconds_y_,
        state_.manual_boundary_y);

    state_.manual_correction_x = manual_x != 0;
    state_.manual_correction_y = manual_y != 0;
    if (!intent.independent_right_axes) {
        // Mouse/legacy point ownership is outside the gamepad policy change.
        persistent_user_active_ = persistent_user_active_ || edit_x != 0 || edit_y != 0;
        state_.normalized = persistent_normalized_;
        state_.user_active = persistent_user_active_;
        state_.source = state_.user_active ? pipeline_contract::DesiredPointSource::UserCorrected :
            cue_continuation_ ? pipeline_contract::DesiredPointSource::CueCarried :
            approach_selected_ ? pipeline_contract::DesiredPointSource::ApproachSelected :
            pipeline_contract::DesiredPointSource::VisionDefault;
    }

    const float exit_seconds = std::max(
        0.050f, config_.boundary_exit_ms / 1000.0f);
    const bool firing_downward = firing_recently && manual_y > 0.0f;
    if (firing_downward) boundary_seconds_y_ = 0.0f;
    state_.manual_exit_requested =
        boundary_seconds_x_ >= exit_seconds ||
        (!firing_downward && boundary_seconds_y_ >= exit_seconds);
    if (state_.manual_exit_requested) {
        state_.manual_correction_x = false;
        state_.manual_correction_y = false;
    } else if (!intent.independent_right_axes &&
               (state_.manual_correction_x || state_.manual_correction_y)) {
        state_.user_active = true;
        state_.source = pipeline_contract::DesiredPointSource::UserCorrected;
    }
    state_.position = point_in_region(state_.normalized, geometry.aim_region);
}

}  // namespace controller_native
