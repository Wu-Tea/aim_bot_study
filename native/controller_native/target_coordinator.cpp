#include "target_coordinator.h"
#include "target_geometry.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace controller_native {
namespace {

float length(pipeline_contract::Vec2f value) noexcept {
    return std::sqrt(value.x * value.x + value.y * value.y);
}

pipeline_contract::Vec2f subtract(
    pipeline_contract::Vec2f lhs,
    pipeline_contract::Vec2f rhs) noexcept {
    return {lhs.x - rhs.x, lhs.y - rhs.y};
}

pipeline_contract::Vec2f add_scaled(
    pipeline_contract::Vec2f value,
    pipeline_contract::Vec2f velocity,
    float seconds) noexcept {
    return {value.x + velocity.x * seconds, value.y + velocity.y * seconds};
}

bool valid_region(const common_native::Box2f& region) noexcept {
    return std::isfinite(region.x) && std::isfinite(region.y) &&
        std::isfinite(region.w) && std::isfinite(region.h) &&
        region.w > 1.0f && region.h > 1.0f;
}

}  // namespace

TargetCoordinator::TargetCoordinator(TargetCoordinatorConfig config)
    : config_(config),
      desired_point_reducer_({
          config.desired_point_traversal_ms,
          config.desired_point_boundary_exit_ms}),
      ads_lifecycle_reducer_({config.ads_target_wait_ms,
          config.ads_nominal_acquisition_ms, config.ads_extension_budget_ms}) {}

void TargetCoordinator::reset_target_owned_state_for_replacement() noexcept {
    // A selector-confirmed replacement is a new person, not a new physical
    // ADS epoch. Clear only state whose coordinate/identity belongs to the
    // previous target.
    geometry_reducer_.reset();
    desired_point_reducer_.reset();
    velocity_ = {};
    capture_error_rate_ = {};
    acceleration_ = {};
    source_id_ = 0;
    previous_firing_velocity_innovation_ = {};
    firing_velocity_observer_active_ = false;
    last_observation_capture_seconds_ = 0.0;
    last_observed_reliability_ = 0.0f;
    enemy_cue_current_ = false;
    enemy_identity_confirmed_ = false;
    enemy_cue_checked_ = false;
    last_observed_normalized_size_ = 0.0f;
    last_observed_target_size_px_ = {};
    settled_frames_ = 0;
    observed_frames_ = 0;
    has_observation_capture_time_ = false;
    fire_requested_ = false;
    observed_fire_eligible_ = false;
    cue_continuation_active_ = false;
    observation_gap_active_ = false;
}

void TargetCoordinator::adopt_candidate_geometry(
    const pipeline_contract::VisionCandidate& candidate,
    bool cue_continuation,
    bool reset_desired_point) noexcept {
    const bool previous_geometry_available =
        geometry_reducer_.snapshot().available;
    geometry_reducer_.adopt(candidate, cue_continuation);
    desired_point_reducer_.adopt_geometry(
        geometry_reducer_.snapshot(),
        cue_continuation,
        reset_desired_point,
        previous_geometry_available);
}

const pipeline_contract::VisionCandidate* TargetCoordinator::choose_candidate(
    const pipeline_contract::VisionObservationBatch& observations,
    pipeline_contract::Vec2f association_anchor) const noexcept {
    if (!observations.selector_identity_protocol) {
        return nullptr;
    }
    // Under the selector-owned protocol, a zero preferred id is an explicit
    // "no selected target" result, not permission to acquire an arbitrary
    // detector candidate. Candidates still enter the batch for diagnostics
    // and memory, but only the selector may grant fresh control ownership.
    if (observations.preferred_source_id == 0) {
        const bool acquisition=observations.selector_cue_acquisition &&
            observations.selector_enemy_cue_current;
        const bool owned = target_lifecycle_reducer_.snapshot().has_target();
        // A source deadline ends actuation, not the selector's identity. A
        // fresh current cue may restore that generation inside the pickup
        // envelope; empty frames and unrelated cues grant no such permission.
        // Cold cue acquisition is explicitly granted by the selector; it must
        // still pass the ADS pickup envelope below and cannot invent a body.
        if (!observations.selector_cue_continuation ||
            !ads_lifecycle_reducer_.snapshot().epoch_active ||
            observations.selector_target_generation == 0 ||
            (!acquisition && (
                observations.selector_target_changed || selector_target_generation_ == 0 ||
                observations.selector_target_generation != selector_target_generation_ ||
                (!owned && !observations.selector_enemy_cue_current))) ||
            observations.count != 1) {
            return nullptr;
        }
        const auto& cue = observations.candidates[0];
        const bool cue_has_region =
            (cue.has_aim_region && valid_region(cue.aim_region_px)) ||
            (cue.has_body_box && valid_region(cue.body_box_px));
        if (cue.source_id != 0 || !cue.has_aim_point || !cue_has_region ||
            !pipeline_contract::finite(cue.aim_px) || (acquisition && cue.has_body_box) ||
            cue.reliability <= 0.0f ||
            cue.cue_confidence <= 0.0f ||
            (!acquisition && (owned
                ? length(subtract(cue.aim_px, association_anchor)) > config_.association_radius_px
                : length(subtract(cue.aim_px, {frame_width_px_*.5f,frame_height_px_*.5f})) >
                    target_scaled_radius(config_.ads_pickup_base_radius_px,cue.normalized_size)))) {
            return nullptr;
        }
        return &cue;
    }
    // The selector protocol carries one authoritative frame-local preferred
    // id. Coordinator scoring must never elect another detection in its place,
    // nor reject that identity a second time because it begins far from the
    // crosshair. ADS output remains bounded by its own response controller.
    const pipeline_contract::VisionCandidate* preferred = nullptr;
    const auto protocol_count = std::min<std::uint32_t>(
        observations.count,
        static_cast<std::uint32_t>(pipeline_contract::kMaxVisionCandidates));
    for (std::uint32_t index = 0; index < protocol_count; ++index) {
        const auto& candidate = observations.candidates[index];
        const bool has_region =
            (candidate.has_aim_region &&
             valid_region(candidate.aim_region_px)) ||
            (candidate.has_body_box && valid_region(candidate.body_box_px));
        if (candidate.source_id == observations.preferred_source_id &&
            candidate.has_aim_point && has_region &&
            candidate.reliability > 0.0f) {
            preferred = &candidate;
            break;
        }
    }
    if (preferred == nullptr) return nullptr;

    // The selected detection owns current-frame person geometry. Re-applying
    // an association radius against an older point would replace fresh
    // geometry with stale control state.
    return preferred;
}

pipeline_contract::TargetPlan TargetCoordinator::no_target_plan(
    double now_seconds,
    std::uint64_t source_frame_id,
    std::uint32_t candidate_count,
    std::uint64_t preferred_source_id) noexcept {
    pipeline_contract::TargetPlan plan{};
    plan.generation = ++generation_;
    plan.source_frame_id = source_frame_id;
    plan.mode = pipeline_contract::ControlMode::Manual;
    ads_lifecycle_reducer_.project(&plan, now_seconds);
    plan.ads_activation_radius_px = config_.ads_activation_radius_px;
    plan.ads_candidate_count = candidate_count;
    plan.ads_preferred_source_id = preferred_source_id;
    return plan;
}

void TargetCoordinator::
set_firing_disturbance_observer_enabled_for_benchmark(
    bool enabled) noexcept {
    config_.firing_disturbance_observer_enabled = enabled;
    previous_firing_velocity_innovation_ = {};
    firing_velocity_observer_active_ = false;
}

pipeline_contract::TargetPlan TargetCoordinator::update(
    const pipeline_contract::VisionObservationBatch& observations,
    const pipeline_contract::IntentState& intent, double now_seconds,
    const TargetControlFeedback& feedback) noexcept {
    gap_diagnostic_reason_="not_needed";
    const auto previous_id=latest_.target_id;
    auto plan=update_impl(observations,intent,now_seconds,feedback);
    auto& d=plan.identity_diagnostics;
    d.gap_reason=gap_diagnostic_reason_;
    d.previous_id=previous_id; d.resulting_id=plan.target_id;
    d.input_generation=observations.selector_target_generation;
    d.fresh_capture=observations.capture_fresh;
    d.continuation_valid=feedback.continuation_valid;
    d.friendly_rejections=observations.rejected_friendly_count;
    d.reliability_rejections=observations.rejected_low_reliability_count;
    d.source_age_ms=has_observation_capture_time_ ?
        static_cast<float>((now_seconds-last_observation_capture_seconds_)*1000.0) : -1.f;
    if (previous_id!=plan.target_id) d.transition=plan.target_id==0 ? "released" :
        previous_id==0 ? "acquired_or_reacquired" : "replaced";
    latest_=plan;
    return plan;
}

pipeline_contract::TargetPlan TargetCoordinator::update_impl(
    const pipeline_contract::VisionObservationBatch& observations,
    const pipeline_contract::IntentState& intent,
    double now_seconds,
    const TargetControlFeedback& feedback) noexcept {
    const float dt = last_update_seconds_ > 0.0
        ? static_cast<float>(std::clamp(now_seconds - last_update_seconds_, 0.0, 0.1))
        : 0.0f;
    ads_lifecycle_reducer_.begin_tick(pipeline_contract::owns_ads_task(intent.activation), now_seconds);
    const auto& ads = ads_lifecycle_reducer_.snapshot();
    if (!pipeline_contract::owns_ads_task(intent.activation)) cue_continuation_active_ = false;
    // A controller tick without a source publication must not synthesize a
    // projected detector point. Association starts from the last source-owned
    // anatomical point; D may still move inside R from user intent between
    // source frames without becoming detector evidence.
    const auto association_anchor =
        geometry_reducer_.snapshot().source_position;
    double observation_capture_seconds = now_seconds;
    const bool source_time_available =
        std::isfinite(observations.source_time_seconds) &&
        (observations.source_time_seconds > 0.0 || now_seconds <= 0.001);
    if (source_time_available) {
        observation_capture_seconds = observations.source_time_seconds;
    }
    bool accepted_fresh_capture = observations.capture_fresh;
    bool stale_capture = false;
    bool duplicate_frame = false;
    if (accepted_fresh_capture && source_time_available) {
        const double source_age_ms =
            (now_seconds - observation_capture_seconds) * 1000.0;
        accepted_fresh_capture =
            source_age_ms >= -0.001 &&
            source_age_ms <
                static_cast<double>(std::max(0.0f, config_.max_observation_age_ms));
        stale_capture = !accepted_fresh_capture;
    }
    if (accepted_fresh_capture && has_processed_capture_) {
        if (source_time_available && has_processed_capture_time_ &&
            observation_capture_seconds <=
                last_processed_capture_seconds_ + 1.0e-6) {
            accepted_fresh_capture = false;
            duplicate_frame = true;
        }
        if (observations.frame_id != 0 && last_processed_frame_id_ != 0 &&
            observations.frame_id <= last_processed_frame_id_) {
            accepted_fresh_capture = false;
            duplicate_frame = true;
        }
        if (!source_time_available && observations.frame_id == 0) {
            accepted_fresh_capture = false;
            stale_capture = true;
        }
    }
    if (observations.capture_fresh && !source_time_available &&
        observations.frame_id == 0) {
        stale_capture = true;
    }
    if (accepted_fresh_capture) {
        has_processed_capture_ = true;
        if (source_time_available) {
            last_processed_capture_seconds_ = observation_capture_seconds;
            has_processed_capture_time_ = true;
        }
        if (observations.frame_id != 0) {
            last_processed_frame_id_ = observations.frame_id;
        }
        if (observations.frame_width_px > 0.0f) {
            frame_width_px_ = observations.frame_width_px;
        }
        if (observations.frame_height_px > 0.0f) {
            frame_height_px_ = observations.frame_height_px;
        }
        if (observations.frame_id != 0) {
            // A fresh empty miss is still a source frame. It must be visible
            // in the trace even though it has no source observation id.
            source_frame_id_ = observations.frame_id;
        }
    }
    if (accepted_fresh_capture && !observations.selector_identity_protocol) {
        // Once a source frame explicitly lacks the selector identity
        // protocol, the last generation is no longer trustworthy. This is
        // the only non-reset path that clears it; manual/ADS lifecycle
        // transitions themselves must not erase identity continuity.
        selector_target_generation_ = 0;
    }
    const pipeline_contract::Vec2f center{
        frame_width_px_ * 0.5f,
        frame_height_px_ * 0.5f,
    };
    const auto admit_selection = [&](pipeline_contract::Vec2f point, float size,
        bool cue, bool replacement, bool fresh_source, bool directed = false) {
        return ads_lifecycle_reducer_.select({
            pipeline_contract::owns_ads_task(intent.activation), cue, replacement,
            directed || length(subtract(point, center)) <= target_scaled_radius(
                config_.ads_pickup_base_radius_px, size), fresh_source,
            observations.selector_cue_acquisition}, now_seconds);
    };
    const auto* candidate = accepted_fresh_capture
        ? choose_candidate(observations, association_anchor)
        : nullptr;
    const bool cue_continuation_candidate = candidate != nullptr &&
        observations.selector_cue_continuation &&
        candidate->source_id == 0 &&
        ads.epoch_active &&
        observations.selector_target_generation != 0 &&
        (observations.selector_cue_acquisition ||
            observations.selector_target_generation == selector_target_generation_);
    if (accepted_fresh_capture) {
        cue_continuation_active_ = cue_continuation_candidate;
    }
    bool current_plan_admitted = false;
    // One evidence predicate serves both replacement and generation commit.
    // The raw changed pulse is not authoritative in a latest-only mailbox.
    const bool selector_generation_evidence = candidate != nullptr &&
        accepted_fresh_capture && observations.selector_identity_protocol &&
        observations.selector_target_generation != 0 &&
        observations.preferred_source_id == candidate->source_id &&
        candidate->reliability > 0.0f;
    const bool generation_changed = selector_generation_evidence &&
        selector_target_generation_ != 0 &&
        observations.selector_target_generation != selector_target_generation_;
    const bool ads_ended_by_target_loss = ads.snap_consumed &&
        ads.terminal_reason == pipeline_contract::AdsDecisionReason::TargetLost;
    const bool selector_replacement = generation_changed &&
        ((target_lifecycle_reducer_.snapshot().has_target() &&
            (observations.preferred_source_id != 0 || observations.selector_cue_acquisition)) ||
         ads_ended_by_target_loss);

    const bool directed_pickup = selector_generation_evidence && candidate->source_id != 0 &&
        intent.independent_right_axes && observations.directed_pickup_epoch != 0 &&
        observations.directed_pickup_epoch == ads.physical_ads_epoch;
    if ((directed_pickup || (selector_replacement && observations.selector_range_transfer)) &&
        pipeline_contract::owns_ads_task(intent.activation)) {
        range_transfer_generation_ = observations.selector_target_generation;
    }
    if (!pipeline_contract::owns_ads_task(intent.activation) ||
        (accepted_fresh_capture && ((!observations.selector_range_transfer && !directed_pickup) || !selector_generation_evidence ||
         observations.selector_target_generation != range_transfer_generation_))) range_transfer_generation_ = 0;
    if (candidate == nullptr) {
        if (!pipeline_contract::owns_ads_task(intent.activation)) {
            ads_lifecycle_reducer_.set_decision_reason(
                pipeline_contract::AdsDecisionReason::None);
        } else if (observations.capture_fresh) {
            // Reject reasons describe a source-frame decision. A controller
            // replay has no new candidate set, so it must preserve the last
            // source reason instead of fabricating a radius/association
            // rejection from an intentionally empty replay batch.
            pipeline_contract::AdsDecisionReason reason =
                pipeline_contract::AdsDecisionReason::None;
            if (!accepted_fresh_capture) {
                reason = duplicate_frame
                    ? pipeline_contract::AdsDecisionReason::DuplicateFrame
                    : stale_capture
                        ? pipeline_contract::AdsDecisionReason::StaleCapture
                        : pipeline_contract::AdsDecisionReason::OldControlEpoch;
            } else if (!observations.selector_identity_protocol) {
                reason =
                    pipeline_contract::AdsDecisionReason::InvalidSelectorProtocol;
            } else if (observations.preferred_source_id == 0) {
                reason = pipeline_contract::AdsDecisionReason::SelectorNoSelection;
            } else if (observations.rejected_friendly_count > 0) {
                reason = pipeline_contract::AdsDecisionReason::FriendlyOrCueReject;
            } else if (observations.rejected_low_reliability_count > 0 ||
                       (observations.count > 0 &&
                        std::all_of(
                            observations.candidates.begin(),
                            observations.candidates.begin() +
                                std::min<std::uint32_t>(
                                    observations.count,
                                    static_cast<std::uint32_t>(
                                        pipeline_contract::kMaxVisionCandidates)),
                            [](const auto& value) {
                                return value.reliability <= 0.0f;
                            }))) {
                reason = pipeline_contract::AdsDecisionReason::LowReliability;
            } else if (observations.count == 0) {
                reason = pipeline_contract::AdsDecisionReason::NoTarget;
            } else if (!target_lifecycle_reducer_.snapshot().has_target() ||
                       (ads.epoch_active && !ads.snap_consumed &&
                        !ads.target_admitted)) {
                reason =
                    pipeline_contract::AdsDecisionReason::InvalidSelectorProtocol;
            } else {
                reason =
                    pipeline_contract::AdsDecisionReason::OutsideAssociationRadius;
            }
            ads_lifecycle_reducer_.reject_source(reason);
        }
    }

    // source_id is frame-local. Only a selector-owned generation may signal a
    // replacement; when that signal is unavailable we deliberately do not
    // infer a switch from an observation id.
    if (selector_generation_evidence && (observations.preferred_source_id != 0 ||
        observations.selector_cue_acquisition)) {
        selector_target_generation_ = observations.selector_target_generation;
    }
    pipeline_contract::TargetLifecycle lifecycle =
        target_lifecycle_reducer_.snapshot().lifecycle;
    float reliability = latest_.reliability;
    bool gap_prediction_valid = false;
    float normalized_size = latest_.normalized_size;
    if (candidate != nullptr) {
        observation_gap_active_ = false;
        // A candidate exists only for an accepted fresh selector result. The
        // old acquisition can therefore resume without replaying stale output.
        pipeline_contract::Vec2f observed_aim_px = candidate->aim_px;
        const bool new_observation_sample =
            accepted_fresh_capture && !cue_continuation_candidate;
        const bool new_target =
            !target_lifecycle_reducer_.snapshot().has_target() ||
            selector_replacement;
        if (selector_replacement) reset_target_owned_state_for_replacement();
        current_plan_admitted = admit_selection(candidate->aim_px,
            candidate->normalized_size, cue_continuation_candidate, selector_replacement, true, directed_pickup);
        const bool assisted_motion_model =
            ads.task_mode ==
                pipeline_contract::ControlMode::BodyLockFollow ||
            ads.task_mode ==
                pipeline_contract::ControlMode::AdsAcquire;
        const bool firing_context =
            intent.fire || feedback.firing_recently;
        // candidate->aim_px and candidate->aim_region_px are selector-owned
        // source geometry. D is adopted or carried inside R below; source
        // velocity is learned only from the source point, never from a manual
        // D correction.
        if (cue_continuation_candidate) {
            if (new_target) {
                target_lifecycle_reducer_.observe(true,selector_replacement);
                ads_lifecycle_reducer_.clear_unadmitted_target_identity();
                observed_frames_=0;
            }
            // A current cue can prove arrival, but a person/cue domain change
            // is not a measured motion or a physical center crossing.
            capture_error_rate_ = {};
            if (latest_.cue_continuation && !new_target &&
                has_observation_capture_time_ &&
                observation_capture_seconds > last_observation_capture_seconds_) {
                const float capture_dt = static_cast<float>(
                    observation_capture_seconds-last_observation_capture_seconds_);
                const auto delta = subtract(observed_aim_px,
                    geometry_reducer_.snapshot().source_position);
                capture_error_rate_ = {delta.x/capture_dt, delta.y/capture_dt};
            } else {
                settled_frames_ = 0;
            }
            adopt_candidate_geometry(*candidate, true, new_target);
            velocity_ = {};
            acceleration_ = {};
            previous_firing_velocity_innovation_ = {};
            firing_velocity_observer_active_ = false;
        } else if (new_target || latest_.cue_continuation) {
            // Cue displacement and a newly measured body point are different
            // geometry domains. Adopt the body immediately, but start motion
            // measurement with this person sample instead of the prior offset.
            target_lifecycle_reducer_.observe(false, selector_replacement);
            ads_lifecycle_reducer_.clear_unadmitted_target_identity();
            adopt_candidate_geometry(*candidate, false, new_target);
            velocity_ = {};
            capture_error_rate_ = {};
            acceleration_ = {};
            previous_firing_velocity_innovation_ = {};
            firing_velocity_observer_active_ = false;
            settled_frames_ = 0;
            observed_frames_ = 1;
        } else if (dt > 0.0f && new_observation_sample) {
            const float observation_dt = has_observation_capture_time_ &&
                    observation_capture_seconds >
                        last_observation_capture_seconds_
                ? static_cast<float>(std::clamp(
                    observation_capture_seconds -
                        last_observation_capture_seconds_,
                    0.001, 0.1))
                : dt;
            // Association has already accepted this fresh selected candidate.
            // Fresh Vision owns both the absolute point and the inter-capture
            // displacement; no controller-rate projection is folded back in.
            const auto position_innovation = subtract(
                observed_aim_px,
                geometry_reducer_.snapshot().source_position);
            capture_error_rate_ = {
                std::clamp(position_innovation.x / observation_dt, -4000.f, 4000.f),
                std::clamp(position_innovation.y / observation_dt, -4000.f, 4000.f)};
            auto velocity_innovation = position_innovation;
            const bool bodylock_motion_model =
                ads.task_mode ==
                    pipeline_contract::ControlMode::BodyLockFollow;
            const bool low_anchor_bodylock_frame =
                bodylock_motion_model && firing_context &&
                (!candidate->has_motion_anchor ||
                 candidate->motion_anchor_score < 0.45f);
            const bool observe_firing_velocity =
                config_.firing_disturbance_observer_enabled &&
                firing_context &&
                (ads.task_mode ==
                     pipeline_contract::ControlMode::AdsAcquire ||
                  (bodylock_motion_model &&
                  low_anchor_bodylock_frame &&
                  length(velocity_) <= 80.0f)) &&
                observed_frames_ >= 2 && !selector_replacement;
            bool persistent_firing_innovation = true;
            if (observe_firing_velocity) {
                if (!firing_velocity_observer_active_) {
                    persistent_firing_innovation = false;
                } else {
                    const float previous_length =
                        length(previous_firing_velocity_innovation_);
                    const float current_length =
                        length(velocity_innovation);
                    const float agreement =
                        previous_firing_velocity_innovation_.x *
                            velocity_innovation.x +
                        previous_firing_velocity_innovation_.y *
                            velocity_innovation.y;
                    persistent_firing_innovation =
                        previous_length <= 0.25f ||
                        current_length <= 0.25f ||
                        agreement >=
                            0.35f * previous_length * current_length;
                }
            }
            // Fresh Vision owns the observed position. Firing disturbance
            // control is only allowed to limit admission into target velocity;
            // otherwise a legitimate center crossing would be held at the old
            // prediction and BodyLock would follow stale position authority.
            if (assisted_motion_model && new_observation_sample &&
                firing_context && observed_frames_ >= 2) {
                const float influence_limit = std::max(
                    0.0f, config_.fire_innovation_limit_px);
                const float velocity_innovation_length =
                    length(velocity_innovation);
                if (influence_limit > 0.0f &&
                    velocity_innovation_length > influence_limit) {
                    const float scale =
                        influence_limit / velocity_innovation_length;
                    velocity_innovation.x *= scale;
                    velocity_innovation.y *= scale;
                }
            }
            auto measured_velocity = pipeline_contract::Vec2f{
                velocity_innovation.x / observation_dt,
                velocity_innovation.y / observation_dt,
            };
            if (observe_firing_velocity) {
                if (!firing_velocity_observer_active_) {
                    firing_velocity_observer_active_ = true;
                    measured_velocity = velocity_;
                } else if (!persistent_firing_innovation) {
                    // An unconfirmed reversal is a firing transient until a
                    // second observation supports it. Neutralize the old
                    // velocity instead of holding it, so uncertainty cannot
                    // become an overshoot tail.
                    measured_velocity = {};
                }
                previous_firing_velocity_innovation_ =
                    velocity_innovation;
            } else {
                previous_firing_velocity_innovation_ = {};
                firing_velocity_observer_active_ = false;
            }
            const auto previous_velocity = velocity_;
            pipeline_contract::Vec2f velocity_delta{
                measured_velocity.x - velocity_.x,
                measured_velocity.y - velocity_.y,
            };
            if (bodylock_motion_model ||
                (firing_context &&
                 ads.task_mode ==
                     pipeline_contract::ControlMode::AdsAcquire)) {
                const float maximum_velocity_delta =
                    std::max(
                        0.0f,
                        config_.
                            bodylock_max_target_acceleration_px_per_second2) *
                    observation_dt;
                const float velocity_delta_length = length(velocity_delta);
                if (maximum_velocity_delta > 0.0f &&
                    velocity_delta_length > maximum_velocity_delta) {
                    const float scale =
                        maximum_velocity_delta / velocity_delta_length;
                    velocity_delta.x *= scale;
                    velocity_delta.y *= scale;
                }
            }
            velocity_.x += velocity_delta.x;
            velocity_.y += velocity_delta.y;
            velocity_.x = std::clamp(velocity_.x, -4000.0f, 4000.0f);
            velocity_.y = std::clamp(velocity_.y, -4000.0f, 4000.0f);
            acceleration_ = {
                std::clamp(
                    (velocity_.x - previous_velocity.x) /
                        observation_dt,
                    -20000.0f, 20000.0f),
                std::clamp(
                    (velocity_.y - previous_velocity.y) /
                        observation_dt,
                    -20000.0f, 20000.0f),
            };
            ++observed_frames_;
            adopt_candidate_geometry(*candidate, false, false);
        } else if (new_observation_sample) {
            adopt_candidate_geometry(*candidate, false, false);
        }
        if (candidate->source_id != 0) {
            source_id_ = candidate->source_id;
        }
        source_frame_id_ = observations.frame_id;
        fire_requested_ = cue_continuation_candidate
            ? false : observations.fire_requested;
        observed_fire_eligible_ = cue_continuation_candidate
            ? false : observations.observed_fire_eligible;
        reliability = std::clamp(candidate->reliability, 0.0f, 1.0f);
        enemy_cue_current_ = observations.selector_enemy_cue_current;
        enemy_identity_confirmed_ =
            observations.selector_enemy_identity_confirmed ||
            enemy_cue_current_;
        enemy_cue_checked_ = observations.selector_enemy_cue_checked;
        normalized_size = std::clamp(candidate->normalized_size, 0.0f, 1.0f);
        last_observed_reliability_ = reliability;
        last_observed_normalized_size_ = normalized_size;
        if (!cue_continuation_candidate &&
            pipeline_contract::finite(candidate->box_size_px) &&
            candidate->box_size_px.x > 0.0f &&
            candidate->box_size_px.y > 0.0f) {
            last_observed_target_size_px_ = candidate->box_size_px;
        }
        if (new_observation_sample || cue_continuation_candidate) {
            last_observation_capture_seconds_ =
                observation_capture_seconds;
            has_observation_capture_time_ = true;
        }
        target_lifecycle_reducer_.observe(
            cue_continuation_candidate,
            false);
        lifecycle = target_lifecycle_reducer_.snapshot().lifecycle;
    } else if (target_lifecycle_reducer_.snapshot().has_target()) {
        const float source_age_ms = static_cast<float>(
            std::max(0.0, (now_seconds - last_observation_capture_seconds_) * 1000.0));
        const bool fresh_no_target = accepted_fresh_capture;
        const bool source_expired = source_age_ms >=
            std::max(0.0f, config_.max_observation_age_ms);
        // Detection already runs before trigger input. Admit its latest
        // selector-owned observation using the SAME pickup rule. This is a
        // lifecycle transition, not another source frame: do not renew age,
        // train motion/settling, or recover from a newer rejected observation.
        if (!observations.capture_fresh && !source_expired &&
            now_seconds >= last_observation_capture_seconds_ &&
            has_observation_capture_time_ && selector_target_generation_ != 0 &&
            source_id_ != 0 && !observation_gap_active_ &&
            lifecycle == pipeline_contract::TargetLifecycle::Observed &&
            last_processed_capture_seconds_ == last_observation_capture_seconds_ &&
            ads.epoch_active && !ads.target_admitted && !ads.snap_consumed &&
            pipeline_contract::owns_ads_task(intent.activation) &&
            intent.right_purpose != pipeline_contract::UserAimIntentPurpose::HandoverTarget &&
            !latest_.manual_exit_requested) {
            current_plan_admitted = admit_selection(
                geometry_reducer_.snapshot().source_position,
                last_observed_normalized_size_, false, false, false);
        }
        const bool same_generation_miss = fresh_no_target &&
            observations.selector_identity_protocol &&
            observations.preferred_source_id == 0 &&
            observations.selector_target_generation != 0 &&
            selector_target_generation_ != 0 &&
            observations.selector_target_generation ==
                selector_target_generation_;

        // Original capture time owns both limits. Prediction expires at the
        // shorter grace; identity and the unfinished ADS task remain valid
        // until the existing hard source deadline. Misses renew neither.
        if (fresh_no_target) {
            observation_gap_active_ = config_.missing_observation_grace_ms > 0.f && same_generation_miss &&
                observations.rejected_friendly_count == 0 &&
                observations.rejected_low_reliability_count == 0;
        }
        const bool retain_identity = config_.missing_observation_grace_ms > 0.f &&
            observation_gap_active_ && !source_expired &&
            pipeline_contract::requests_target_search(intent.activation) &&
            intent.right_purpose != pipeline_contract::UserAimIntentPurpose::HandoverTarget &&
            !latest_.manual_exit_requested;
        const auto& region = geometry_reducer_.snapshot().aim_region;
        const auto offset = feedback.continuation_offset_px;
        // A short-lived identity is not permission to extrapolate arbitrarily.
        // Stop prediction once camera/target displacement leaves the last
        // observed half-region support; reacquisition still owns new pixels.
        gap_prediction_valid = source_age_ms <= config_.missing_observation_grace_ms &&
            feedback.continuation_valid &&
            pipeline_contract::finite(offset) && geometry_reducer_.snapshot().available && region.w > 0 && region.h > 0 &&
            std::fabs(offset.x) <= region.w * .5f &&
            std::fabs(offset.y) <= region.h * .5f;
        gap_diagnostic_reason_ = retain_identity ?
            (source_age_ms > config_.missing_observation_grace_ms ? "prediction_deadline" :
             gap_prediction_valid ? "bridged" : feedback.continuation_valid ?
                "identity_only_prediction_outside_region" : feedback.continuation_rejection) :
            source_expired ? "source_expired" :
            config_.missing_observation_grace_ms<=0 ? "grace_disabled" :
            (fresh_no_target && !same_generation_miss) ? "selector_generation_not_continuous" :
            observations.rejected_friendly_count>0 ? "friendly_rejection" :
            observations.rejected_low_reliability_count>0 ? "reliability_rejection" :
            !observation_gap_active_ ? "no_active_gap" :
            !pipeline_contract::requests_target_search(intent.activation) ? "scope_inactive" :
            intent.right_purpose==pipeline_contract::UserAimIntentPurpose::HandoverTarget ? "manual_handover" :
            latest_.manual_exit_requested ? "manual_exit" :
            !feedback.continuation_valid ? feedback.continuation_rejection : "invalid_continuation";
        const auto disposition = retain_identity ? AdsTargetDisposition::Retain :
            ads_lifecycle_reducer_.missing({
                pipeline_contract::owns_ads_task(intent.activation), true, fresh_no_target,
                source_expired || observation_gap_active_, same_generation_miss}, now_seconds);
        if (!retain_identity) observation_gap_active_ = false;
        if (disposition == AdsTargetDisposition::Release) {
            target_lifecycle_reducer_.clear();
            enemy_cue_current_ = false;
            enemy_identity_confirmed_ = false;
            enemy_cue_checked_ = false;
            cue_continuation_active_ = false;
            observation_gap_active_ = false;
            source_id_ = 0;
            geometry_reducer_.reset();
            desired_point_reducer_.reset();
            observed_frames_ = 0;
        }
        // Both paths publish no target; only Release discards owned identity.
        if (disposition == AdsTargetDisposition::Wait ||
            disposition == AdsTargetDisposition::Release) {
            settled_frames_ = 0;
            last_update_seconds_ = now_seconds;
            return no_target_plan(
                now_seconds,
                observations.frame_id,
                observations.count + observations.rejected_friendly_count +
                    observations.rejected_low_reliability_count,
                observations.preferred_source_id);
        }
        // No source publication occurred on this controller tick. Continue
        // the exact last source-owned point and authority until the next fresh
        // result or the hard source-age safety gate above. Do not project,
        // decay, or create a synthetic lifecycle transition.
        lifecycle = latest_.lifecycle;
        reliability = last_observed_reliability_;
        normalized_size = last_observed_normalized_size_;
    } else {
        (void)ads_lifecycle_reducer_.missing(
            {pipeline_contract::owns_ads_task(intent.activation), false, accepted_fresh_capture, false, false}, now_seconds);
        last_update_seconds_ = now_seconds;
        return no_target_plan(
            now_seconds,
            observations.frame_id,
            observations.count + observations.rejected_friendly_count +
                observations.rejected_low_reliability_count,
            observations.preferred_source_id);
    }

    // Mouse/legacy admission may choose a bounded approach point. Gamepad
    // keeps the current source chest estimate throughout ADS and BodyLock.
    if (current_plan_admitted && !intent.independent_right_axes) {
        desired_point_reducer_.select_acquisition_point(
            geometry_reducer_.snapshot(), center, config_.settle_radius_px);
    }

    // Interpret per-axis manual authority and explicit exit independently
    // from the gamepad source-owned point. Legacy input may still edit D.
    desired_point_reducer_.reduce_manual(
        intent, geometry_reducer_.snapshot(), center, config_.settle_radius_px,
        target_lifecycle_reducer_.snapshot().has_target(), feedback.firing_recently, dt);

    pipeline_contract::TargetPlan plan{};
    plan.generation = ++generation_;
    plan.source_frame_id = source_frame_id_;
    plan.source_observation_id = cue_continuation_active_
        ? 0 : candidate != nullptr ? source_id_ : 0;
    plan.target_id = target_lifecycle_reducer_.snapshot().target_id;
    plan.lifecycle = lifecycle;
    plan.observation_gap = observation_gap_active_;
    plan.direct_person_observation = accepted_fresh_capture &&
        candidate != nullptr && !cue_continuation_candidate &&
        candidate->source_id != 0 && observations.frame_id != 0 &&
        source_frame_id_ == observations.frame_id;
    plan.current_cue_observation = accepted_fresh_capture &&
        cue_continuation_candidate && observations.frame_id != 0 &&
        source_frame_id_ == observations.frame_id;
    const auto& geometry = geometry_reducer_.snapshot();
    const auto& desired = desired_point_reducer_.snapshot();
    plan.source_aim_px = geometry.source_position;
    plan.aim_region_px = geometry.aim_region;
    plan.aim_region_source = geometry.source;
    plan.has_aim_region = geometry.available;
    plan.aim_px = desired.position;
    plan.desired_point_normalized = desired.normalized;
    plan.desired_point_source = desired.source;
    plan.manual_correction_x = desired.manual_correction_x;
    plan.manual_correction_y = desired.manual_correction_y;
    plan.manual_boundary_x = desired.manual_boundary_x;
    plan.manual_boundary_y = desired.manual_boundary_y;
    plan.manual_exit_requested = desired.manual_exit_requested;
    if (plan.manual_exit_requested && !selector_replacement) range_transfer_generation_ = 0;
    if (plan.observation_gap) {
        const auto offset = feedback.continuation_offset_px;
        plan.gap_prediction_valid = gap_prediction_valid;
        if (plan.gap_prediction_valid) {
            plan.aim_px = add_scaled(plan.aim_px, offset, 1.f);
            plan.source_aim_px = add_scaled(plan.source_aim_px, offset, 1.f);
            plan.aim_region_px.x += offset.x;plan.aim_region_px.y += offset.y;
        }
    }
    plan.error_px = subtract(plan.aim_px, center);
    const pipeline_contract::Vec2f screen_velocity = velocity_;
    plan.velocity_px_per_sec = screen_velocity;
    plan.acceleration_px_per_sec2 = acceleration_;
    plan.observation_age_ms = static_cast<float>((now_seconds - last_observation_capture_seconds_) * 1000.0);
    if (plan.observation_gap) plan.observation_gap_remaining_ms = std::max(0.0f,
        std::min(config_.missing_observation_grace_ms, config_.max_observation_age_ms) - plan.observation_age_ms);
    plan.confidence = reliability;
    plan.reliability = reliability;
    plan.enemy_cue_current = enemy_cue_current_;
    plan.enemy_identity_confirmed = enemy_identity_confirmed_;
    plan.enemy_cue_checked = enemy_cue_checked_;
    plan.normalized_size = normalized_size;
    const float error_length = length(plan.error_px);
    plan.ads_activation_radius_px = config_.ads_activation_radius_px;
    plan.ads_raw_error_px = plan.error_px;
    plan.ads_candidate_count = std::min<std::uint32_t>(
        observations.count,
        static_cast<std::uint32_t>(pipeline_contract::kMaxVisionCandidates));
    plan.ads_preferred_source_id = observations.preferred_source_id;
    plan.ads_selected_source_id = candidate != nullptr
        ? candidate->source_id : 0;
    plan.selector_target_generation = selector_target_generation_;
    // Expose the consumed/effective identity boundary. The raw selector
    // changed pulse is intentionally not authoritative because latest-only
    // delivery may skip it or deliver a spurious pulse for the same gen.
    plan.selector_target_changed = selector_replacement;
    plan.cue_continuation = cue_continuation_active_;
    plan.ads_target_size_px = last_observed_target_size_px_;
    if (candidate != nullptr && !cue_continuation_candidate) {
        plan.ads_activation_radius_px = target_scaled_radius(
            config_.ads_activation_radius_px,
            candidate->normalized_size);
    }
    plan.source_capture_age_ms = has_observation_capture_time_
        ? static_cast<float>(std::max(
            0.0, (now_seconds - last_observation_capture_seconds_) * 1000.0))
        : plan.observation_age_ms;
    const float response_scale = std::max(
        0.0f, feedback.aim_response_px_per_stick_second);
    const pipeline_contract::Vec2f residual_error_rate = (observed_frames_ >= 2 || cue_continuation_candidate)
        ? capture_error_rate_
        : pipeline_contract::Vec2f{
            screen_velocity.x -
                feedback.previous_delivered_stick.x * response_scale,
            screen_velocity.y +
                feedback.previous_delivered_stick.y * (feedback.aim_response_y_px_per_stick_second > 0.f
                    ? feedback.aim_response_y_px_per_stick_second : response_scale),
    };
    plan.predicted_terminal_error_px = add_scaled(
        plan.error_px, residual_error_rate, config_.handoff_prediction_seconds);
    plan.radial_closing_velocity_px_per_sec = error_length > 0.001f
        ? -(plan.error_px.x * residual_error_rate.x +
            plan.error_px.y * residual_error_rate.y) / error_length
        : 0.0f;
    const float predicted_radial_error = error_length > 1.0f
        ? (plan.predicted_terminal_error_px.x * plan.error_px.x +
           plan.predicted_terminal_error_px.y * plan.error_px.y) / error_length
        : 0.0f;
    const float completion_radius = std::max(
        1.0f, config_.settle_radius_px);
    const float cross_corridor_radius = completion_radius *
        (1.0f + 2.0f *
            std::clamp(length(screen_velocity) / 120.0f, 0.0f, 1.0f));
    const bool inside_capture_set =
        error_length <= completion_radius &&
        (!cue_continuation_candidate || length(plan.predicted_terminal_error_px) <= completion_radius) &&
        std::fabs(predicted_radial_error) <= completion_radius &&
        plan.radial_closing_velocity_px_per_sec <=
            config_.handoff_max_closing_velocity_px_per_sec;
    const bool same_capture_domain = latest_.cue_continuation == cue_continuation_candidate;
    if (candidate != nullptr && accepted_fresh_capture) {
        if (!same_capture_domain) settled_frames_ = 0;
        if (inside_capture_set && same_capture_domain) {
            ++settled_frames_;
        } else {
            settled_frames_ = 0;
        }
    }
    const bool previous_target_same = latest_.target_id != 0 &&
        latest_.target_id == target_lifecycle_reducer_.snapshot().target_id;
    const float previous_error_length = length(latest_.error_px);
    const float current_error_length = length(plan.error_px);
    const float radial_error_dot = latest_.error_px.x * plan.error_px.x +
        latest_.error_px.y * plan.error_px.y;
    // A sign flip on one noisy axis is not a center crossing. Both source
    // samples must enter the same bounded reticle corridor; otherwise a large
    // detector/aim-geometry jump can look like a physical pass through center.
    const bool cross_geometry_continuous =
        previous_error_length <= cross_corridor_radius &&
        current_error_length <= cross_corridor_radius;
    const bool center_cross = previous_target_same && candidate != nullptr &&
        same_capture_domain &&
        accepted_fresh_capture && previous_error_length >= 6.0f &&
        current_error_length >= 2.0f && cross_geometry_continuous &&
        radial_error_dot < -std::max(
            4.0f, previous_error_length * current_error_length * 0.25f);
    ads_lifecycle_reducer_.advance(pipeline_contract::owns_ads_task(intent.activation),
        settled_frames_ >= config_.settle_frames, center_cross, now_seconds);
    plan.mode = intent.activation == pipeline_contract::AssistActivation::Application
        ? pipeline_contract::ControlMode::BodyLockFollow : ads.task_mode;
    // Geometry and completion evidence are resolved before projecting ADS
    // state, so the plan publishes one post-transition lifecycle snapshot.
    ads_lifecycle_reducer_.project(&plan, now_seconds);
    // Carry only the BodyLock position deadline of this identity and physical
    // LT press. Crossing the center at speed is not evidence of steady follow.
    if (intent.independent_right_axes && pipeline_contract::owns_ads_task(intent.activation) &&
        plan.mode == pipeline_contract::ControlMode::BodyLockFollow && !plan.manual_exit_requested) {
        if (!previous_target_same && plan.direct_person_observation) {
            plan.bodylock_transfer_elapsed_seconds = 0.0f;
        } else if (previous_target_same && latest_.physical_ads_epoch == plan.physical_ads_epoch &&
                   latest_.bodylock_transfer_elapsed_seconds >= 0.0f) {
            plan.bodylock_transfer_elapsed_seconds = latest_.bodylock_transfer_elapsed_seconds + dt;
        }
        if (plan.bodylock_transfer_elapsed_seconds >= 0.0f && plan.direct_person_observation &&
            settled_frames_ >= config_.settle_frames &&
            length(plan.predicted_terminal_error_px) <= completion_radius &&
            length(subtract(plan.predicted_terminal_error_px, plan.error_px)) <= completion_radius) {
            plan.bodylock_transfer_elapsed_seconds = -1.0f;
        }
    }
    plan.ads_plan_admitted = current_plan_admitted;
    plan.ads_demand = std::clamp(
        error_length / std::max(1.0f, config_.ads_activation_radius_px),
        0.0f, 1.0f);
    plan.bodylock_demand = std::clamp(
        std::max(
            error_length / 40.0f,
            length(screen_velocity) / 600.0f),
        0.0f, 1.0f);
    // A fixed pixel radius is too small for close targets: the upper-body aim
    // point can move far from the reticle during a climb, slide, or jump while
    // the target still fills the capture. Let observed body geometry expand
    // the continuation range, while small/far targets retain the conservative
    // base radius.
    const float observed_body_size =
        (lifecycle == pipeline_contract::TargetLifecycle::Observed || cue_continuation_active_)
        ? normalized_size
        : 0.0f;
    const float bodylock_continuation_radius = target_scaled_radius(
        config_.bodylock_activation_radius_px,
        observed_body_size);
    plan.position_arrival_radius_px = plan.mode == pipeline_contract::ControlMode::AdsAcquire
        ? config_.ads_arrival_radius_px : config_.bodylock_arrival_radius_px;
    plan.position_response_radius_px = plan.mode == pipeline_contract::ControlMode::AdsAcquire
        ? target_scaled_radius(config_.ads_pickup_base_radius_px, observed_body_size)
        : bodylock_continuation_radius;
    const bool bodylock_outside_activation_range =
        plan.mode == pipeline_contract::ControlMode::BodyLockFollow &&
        error_length > bodylock_continuation_radius &&
        !(range_transfer_generation_ != 0 && range_transfer_generation_ == selector_target_generation_ &&
          !plan.observation_gap && lifecycle == pipeline_contract::TargetLifecycle::Observed);
    if (bodylock_outside_activation_range &&
        plan.ads_decision_reason == pipeline_contract::AdsDecisionReason::None) {
        plan.ads_decision_reason =
            pipeline_contract::AdsDecisionReason::BodylockOutsideContinuation;
        ads_lifecycle_reducer_.set_decision_reason(plan.ads_decision_reason);
    }
    float enemy_authority_scale = 1.0f;
    if (config_.visual_authority_enabled && !plan.enemy_cue_current) {
        if (plan.enemy_identity_confirmed) {
            enemy_authority_scale =
                config_.confirmed_enemy_cue_loss_authority_scale;
        } else if (!plan.enemy_cue_checked) {
            enemy_authority_scale = config_.unchecked_enemy_authority_scale;
        } else if (error_length <= config_.enemy_cue_expected_radius_px) {
            enemy_authority_scale =
                config_.unconfirmed_enemy_near_authority_scale;
        } else {
            enemy_authority_scale =
                config_.unconfirmed_enemy_search_authority_scale;
        }
    }
    const float configured_authority = std::clamp(
        config_.max_authority, 0.0f, 1.0f);
    const float bodylock_visual_authority = std::clamp(
        reliability * std::clamp(enemy_authority_scale, 0.0f, 1.0f),
        0.0f,
        1.0f);
    // Admission answers whether ADS may act. Once admitted, cue, visibility,
    // distance and detector reliability are selector evidence only; none of
    // them is allowed to become a second ADS gain control. BodyLock remains
    // evidence-scaled so an uncertain/corpse-shaped person cannot receive the
    // same continuing authority as confirmed enemy evidence.
    plan.visual_authority =
        plan.mode == pipeline_contract::ControlMode::AdsAcquire
        ? configured_authority
        : bodylock_visual_authority;
    plan.aim_authority =
        plan.mode == pipeline_contract::ControlMode::Manual ||
            bodylock_outside_activation_range ||
            (plan.observation_gap && !plan.gap_prediction_valid)
        ? 0.0f
        : plan.mode == pipeline_contract::ControlMode::AdsAcquire
            ? configured_authority
            : std::min(configured_authority, bodylock_visual_authority);
    plan.response_scale = std::max(
        50.0f, feedback.aim_response_px_per_stick_second);
    plan.response_scale_y = feedback.aim_response_y_px_per_stick_second > 0.f
        ? feedback.aim_response_y_px_per_stick_second : plan.response_scale;
    plan.response_confidence = std::clamp(
        feedback.aim_response_confidence, 0.0f, 1.0f);
    plan.error_rate_px_per_sec = capture_error_rate_;
    if (screen_velocity.y < -config_.jump_fall_velocity_px_per_second) {
        plan.motion = pipeline_contract::TargetMotion::Jump;
    } else if (screen_velocity.y > config_.jump_fall_velocity_px_per_second) {
        plan.motion = pipeline_contract::TargetMotion::Fall;
    } else if (
        std::fabs(screen_velocity.x) >
        config_.jump_fall_velocity_px_per_second) {
        plan.motion = pipeline_contract::TargetMotion::Strafe;
    } else {
        plan.motion = pipeline_contract::TargetMotion::Steady;
    }
    plan.fire_authority = observed_fire_eligible_ && !plan.cue_continuation && !plan.observation_gap;
    plan.fire_requested = fire_requested_ && !plan.observation_gap;
    plan.fire_suppression = plan.fire_authority
        ? pipeline_contract::FireSuppressionReason::None
        : lifecycle == pipeline_contract::TargetLifecycle::CueContinuation
            ? pipeline_contract::FireSuppressionReason::Stale
            : error_length > 6.0f
                ? pipeline_contract::FireSuppressionReason::LargeError
                : length(screen_velocity) > 120.0f
                    ? pipeline_contract::FireSuppressionReason::HighVelocity
                    : pipeline_contract::FireSuppressionReason::Ambiguous;
    last_update_seconds_ = now_seconds;
    return plan;
}

void TargetCoordinator::begin_ads_epoch(
    std::uint64_t epoch, double now_seconds) noexcept {
    cue_continuation_active_ = false;
    observation_gap_active_ = false;
    // Fire eligibility belongs to an observation in this control epoch.
    // Warm target geometry may start aiming but cannot replay an old shot.
    observed_fire_eligible_ = false;
    fire_requested_ = false;
    ads_lifecycle_reducer_.begin_epoch(epoch, now_seconds);
}

void TargetCoordinator::reset() noexcept {
    latest_ = {};
    geometry_reducer_.reset();
    target_lifecycle_reducer_.reset();
    desired_point_reducer_.reset();
    ads_lifecycle_reducer_.reset();
    velocity_ = {};
    capture_error_rate_ = {};
    acceleration_ = {};
    previous_firing_velocity_innovation_ = {};
    firing_velocity_observer_active_ = false;
    source_id_ = 0;
    generation_ = 0;
    source_frame_id_ = 0;
    last_processed_frame_id_ = 0;
    last_observation_capture_seconds_ = 0.0;
    last_processed_capture_seconds_ = 0.0;
    last_update_seconds_ = 0.0;
    last_observed_reliability_ = 0.0f;
    enemy_cue_current_ = false;
    enemy_identity_confirmed_ = false;
    enemy_cue_checked_ = false;
    last_observed_normalized_size_ = 0.0f;
    last_observed_target_size_px_ = {};
    settled_frames_ = 0;
    observed_frames_ = 0;
    has_observation_capture_time_ = false;
    has_processed_capture_ = false;
    has_processed_capture_time_ = false;
    fire_requested_ = false;
    observed_fire_eligible_ = false;
    cue_continuation_active_ = false;
    observation_gap_active_ = false;
    selector_target_generation_ = 0;
    range_transfer_generation_ = 0;
    frame_width_px_ = 480.0f;
    frame_height_px_ = 416.0f;
}

}  // namespace controller_native
