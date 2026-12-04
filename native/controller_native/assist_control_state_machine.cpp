#include "assist_control_state_machine.h"

namespace controller_native {

void AssistControlStateMachine::update_pickup_gesture(const AssistControlStateMachineInput& input) noexcept {
    if (!input.physical_ads_held || input.observation_gap || input.cue_continuation) {
        pickup_stick_ = {};
        return;
    }
    // Measure a new push from the lightest position of the original held
    // gesture. Gradual release cannot renew it; each axis can be spent once.
    const auto update_axis = [&](float& held, float raw, float filtered, bool correction, float transfer) {
        const float added_travel = std::fabs(raw) - std::fabs(held);
        if (held * filtered <= 0.f || correction || transfer > 0.f ||
            added_travel > input.manual_onset_travel) {
            held = 0.f;
        } else if (std::fabs(raw) < std::fabs(held)) {
            held = raw;
        }
    };
    update_axis(pickup_stick_.x, input.manual_stick.x, input.filtered_manual_stick.x,
        input.manual_correction_x, input.transfer_manual_authority.x);
    update_axis(pickup_stick_.y, input.manual_stick.y, input.filtered_manual_stick.y,
        input.manual_correction_y, input.transfer_manual_authority.y);
}

pipeline_contract::Vec2f AssistControlStateMachine::cooperative_output(
    const AssistControlStateMachineInput& input,
    pipeline_contract::Vec2f manual,
    pipeline_contract::Vec2f intent_manual,
    pipeline_contract::Vec2f ai,
    AssistControlStateMachineOutput* decision) const noexcept {
    const float material = std::max(
        0.0f, config_.material_ai_axis_output);
    // Mouse ingress already owns physical-speed escape. Only an explicit
    // per-axis conflict may reduce ordinary native input after target
    // admission. Shared gamepad arbitration remains below, unchanged.
    if (config_.direct_mouse_manual &&
        (input.mode == pipeline_contract::ControlMode::BodyLockFollow ||
         input.mode == pipeline_contract::ControlMode::AdsAcquire)) {
        const bool ads = input.mode == pipeline_contract::ControlMode::AdsAcquire;
        const bool manual_safe = ads &&
            (input.ads_acquisition_state == pipeline_contract::AdsAcquisitionState::AcquiringManualSafe ||
             input.ads_acquisition_state == pipeline_contract::AdsAcquisitionState::AcquiringExtended);
        const auto choose_axis = [&](float original, float target, float error, bool vertical) {
            if (!ads && config_.mouse_bodylock_deadzone > 0.0f &&
                std::fabs(original) <= config_.mouse_bodylock_deadzone &&
                (vertical ? input.filtered_manual_stick.y : input.filtered_manual_stick.x) == 0.0f) {
                // The same BodyLock envelope owns intent AND actuation:
                // noise cannot edit D upstream or reappear as raw M here.
                // Lifecycle/handover passthrough returned before this path.
                auto quiet = judge_mouse_manual_axis(0, target, error,
                    input.visual_authority, config_.bodylock_manual_weight,
                    std::max(1.0f, config_.capture_settle_radius_px),
                    config_.mouse_response_px_per_second, material);
                if (original != 0) {
                    quiet.retention = 0;
                    quiet.conflict = MouseManualConflict::Deadzone;
                }
                return quiet;
            }
            const bool correction = vertical ? input.manual_correction_y : input.manual_correction_x;
            const bool protected_recoil = ads && vertical && input.firing &&
                original < 0 && input.filtered_manual_stick.y < -material;
            const bool safe_manual = manual_safe && std::fabs(original) > material &&
                (std::fabs(target) <= material || original * target < 0);
            if (correction || protected_recoil || safe_manual) {
                MouseManualAxisDecision kept;
                kept.retained_manual = kept.final = original;
                return kept;
            }
            return judge_mouse_manual_axis(original, target, error,
                input.visual_authority,
                manual_safe ? 1.0f : config_.bodylock_manual_weight,
                std::max(1.0f, config_.capture_settle_radius_px),
                config_.mouse_response_px_per_second, material);
        };
        decision->mouse_x = choose_axis(manual.x, ai.x, input.target_error_px.x, false);
        decision->mouse_y = choose_axis(manual.y, ai.y, -input.target_error_px.y, true);
        return finite_or_zero({decision->mouse_x.final, decision->mouse_y.final});
    }
    const float target_settle_radius = std::max(
        1.0f, config_.capture_settle_radius_px);

    const auto smoothstep = [](float value) noexcept {
        const float t = std::clamp(value, 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    };

    // A small axis inside a strongly dominant orthogonal gesture is usually
    // stick coupling, not an independent request. The broad smooth band is
    // intentional: geometry must not create a replacement hard threshold.
    const auto coupling_weight = [&smoothstep](
        float axis,
        float orthogonal_axis) noexcept {
        constexpr float kRatioBegin = 1.25f;
        constexpr float kRatioFull = 3.0f;
        constexpr float kRatioDenominatorFloor = 0.02f;
        const float ratio = std::fabs(orthogonal_axis) /
            std::max(std::fabs(axis), kRatioDenominatorFloor);
        return smoothstep(
            (ratio - kRatioBegin) / (kRatioFull - kRatioBegin));
    };

    // A deliberate single-axis pull must eventually hand back to AI when
    // physically released. The handback follows bias-centered motion, so
    // it is continuous across the filtered deadzone without treating a
    // calibrated static offset as a held gesture.
    const auto release_weight = [&smoothstep](float axis) noexcept {
        constexpr float kCenteredIntentReleaseBand = 0.02f;
        return 1.0f - smoothstep(
            std::fabs(axis) / kCenteredIntentReleaseBand);
    };

    const auto solve_axis = [
        this, &input, material, target_settle_radius, &smoothstep](
        float native_axis,
        float intent_axis,
        float orthogonal_intent_axis,
        float desired_axis,
        bool vertical,
        const auto& coupling,
        const auto& release) noexcept {
        const float manual_weight = config_.use_gamepad_intent_for_arbitration
            ? std::clamp(vertical ? input.manual_axis_activity.y : input.manual_axis_activity.x, 0.0f, 1.0f)
            : 1.0f;
        const auto blend_manual = [desired_axis, manual_weight](float proposed) {
            return desired_axis + (proposed - desired_axis) * manual_weight;
        };
        // Down-stick while firing is a separate recoil/user authority. It
        // must remain independent of target positioning on Y; ADS may
        // still own X and every non-downward axis in the same tick.
        if (input.mode == pipeline_contract::ControlMode::AdsAcquire &&
            vertical && input.firing && intent_axis < 0.0f &&
            input.filtered_manual_stick.y < -material) {
            return blend_manual(native_axis);
        }
        // ADS owns positioning after admission. A carried gesture may supply
        // physically feasible closing work, but cannot refill the brake or
        // reverse the snap. Fresh corrections and explicit exit retain their
        // separate manual authority.
        const bool intentional_correction = vertical
            ? input.manual_correction_y
            : input.manual_correction_x;
        if (input.mode == pipeline_contract::ControlMode::AdsAcquire) {
            if (config_.use_gamepad_intent_for_arbitration && !intentional_correction &&
                std::isfinite(desired_axis)) {
                const float work = vertical ? input.position_manual_work.y : input.position_manual_work.x;
                return std::clamp(desired_axis + work*manual_weight, -1.f, 1.f);
            }
            const bool manual_safe_phase =
                input.ads_acquisition_state ==
                    pipeline_contract::AdsAcquisitionState::AcquiringExtended ||
                input.ads_acquisition_state ==
                    pipeline_contract::AdsAcquisitionState::AcquiringManualSafe;
            // Elapsed acquisition time does not turn a carried gamepad
            // acquisition gesture into a correction. IntentFilter owns that
            // per-axis transition; keep its decision through every ADS phase.
            // Legacy input retains its existing timeout-based arbitration.
            if (manual_safe_phase || intentional_correction) {
                // A fresh post-admission correction already owns this axis.
                // Honor its existing authority band without waiting for ADS
                // timeout. Carry-in gestures remain target-first. Neutral or
                // aligned input still permits the target solver's work.
                if (std::fabs(intent_axis) > material &&
                    (!std::isfinite(desired_axis) ||
                     std::fabs(desired_axis) <= material ||
                     intent_axis * desired_axis < 0.0f)) {
                    if (config_.use_gamepad_intent_for_arbitration &&
                        !intentional_correction && std::isfinite(desired_axis)) {
                        return std::clamp(desired_axis, -1.0f, 1.0f);
                    }
                    return blend_manual(native_axis);
                }
            } else {
                if (std::isfinite(desired_axis) &&
                    std::fabs(desired_axis) > material) {
                    return std::clamp(desired_axis, -1.0f, 1.0f);
                }
                // A current-target correction has manual authority, independent
                // of the source-owned anatomical point. With no material
                // solver work, apply the existing per-axis intent weight.
                return intentional_correction ? native_axis * manual_weight : 0.0f;
            }
        }
        if (!std::isfinite(desired_axis)) {
            return native_axis;
        }
        // The held pointing gesture already requested this target. Its
        // BodyLock solution includes both braking and sustaining target motion.
        if (input.mode == pipeline_contract::ControlMode::BodyLockFollow &&
            (vertical ? pickup_stick_.y : pickup_stick_.x) != 0.f &&
            !(vertical && input.firing && intent_axis < 0.f)) {
            const float work = vertical ? input.position_manual_work.y : input.position_manual_work.x;
            return std::clamp(desired_axis + work * manual_weight, -1.f, 1.f);
        }
        if (std::fabs(desired_axis) <= material) {
            // Only the solver can request a position hold. Shaping may cross
            // zero while a moving target still requires nonzero work; retain
            // its existing arbitration rather than reinterpret that transient
            // as arrival. At D, an actual zero request remains an owned T.
            if (!config_.use_gamepad_intent_for_arbitration) return native_axis;
            if (!(vertical ? input.solver_hold_y : input.solver_hold_x)) return native_axis;
            return native_axis * manual_weight;
        }

        if (!config_.use_gamepad_intent_for_arbitration &&
            input.mode == pipeline_contract::ControlMode::BodyLockFollow &&
            (vertical ? input.carried_acquisition_y : input.carried_acquisition_x) &&
            std::fabs(intent_axis) > material &&
            intent_axis * desired_axis < 0.0f) {
            const float activity = std::clamp(vertical
                ? input.manual_axis_activity.y : input.manual_axis_activity.x,
                0.0f, 1.0f);
            // Preserve the adaptive legacy release policy. Canonical gamepad
            // BodyLock uses the same brake for every gesture purpose below.
            return std::clamp(desired_axis +
                (native_axis - desired_axis) * activity, -1.0f, 1.0f);
        }

        const bool compatible = intent_axis * desired_axis > 0.0f;
        if (compatible) {
            // AI is the desired total T, not another stick to add on top
            // of M. Correct manual contribution therefore reduces the
            // missing work; a stronger native request remains untouched.
            if (native_axis * desired_axis > 0.0f &&
                std::fabs(native_axis) >= std::fabs(desired_axis)) {
                return blend_manual(native_axis);
            }
            return std::clamp(desired_axis, -1.0f, 1.0f);
        }

        // Explicit opposing input keeps the existing bounded escape
        // authority. A minor component of a dominant 2-D positioning
        // gesture may instead yield continuously to the target proposal.
        // ADS has full authority for that coupled component; BodyLock earns
        // it only from clear current evidence.
        constexpr float kOrdinaryOpposingDamping = 0.35f;
        constexpr float kDownwardOpposingDamping = 0.10f;
        const bool downward = vertical && intent_axis < 0.0f;
        float damping_ratio = downward
            ? kDownwardOpposingDamping
            : kOrdinaryOpposingDamping;
        if (downward && input.firing) damping_ratio = 0.0f;
        float evidence =
            input.mode == pipeline_contract::ControlMode::AdsAcquire
            ? 1.0f
            : std::clamp(
                (input.visual_authority - 0.65f) / 0.35f,
                0.0f,
                1.0f);
        const bool gamepad_follow = config_.use_gamepad_intent_for_arbitration &&
            input.mode == pipeline_contract::ControlMode::BodyLockFollow;
        if (gamepad_follow) {
            // One local friction rule, not an inference that the player made
            // a mistake. Reuse the arrival envelope continuously; outside it
            // opposing AI cannot slow a deliberate transfer. The solver's
            // corrected measurement is shared here, without a crossing latch.
            const float error = vertical ? input.target_error_px.y : input.target_error_px.x;
            evidence *= input.cue_continuation || input.observation_gap ? 0.0f
                : 1.0f - smoothstep(std::fabs(error) / target_settle_radius);
            const float transfer_direction = vertical ? transfer_direction_.y : transfer_direction_.x;
            evidence *= transfer_direction * intent_axis > 0.0f ? 1.0f - manual_weight : 1.0f;
        }
        // Adaptive input is bias-centered; gamepad input is unmodified raw.
        // Its continuous weight below removes neutral intent from arbitration
        // without filtering the physical passthrough or weighting it twice.
        const float native_magnitude = std::fabs(config_.use_gamepad_intent_for_arbitration
            ? native_axis : intent_axis);
        const float damping = std::min(
            native_magnitude * damping_ratio * evidence,
            std::fabs(desired_axis));
        const float retained = std::max(0.0f, native_magnitude - damping);
        const float retained_axis = native_magnitude > 0.0f
            ? std::copysign(retained, intent_axis)
            : 0.0f;
        // Each gamepad axis keeps its own held authority, including a new
        // identity acquired during a transfer. Only physical release spends
        // the existing 15%-30% activity band to yield to the solver's total.
        if (gamepad_follow) return std::clamp(blend_manual(retained_axis), -1.0f, 1.0f);

        // Down-stick remains a protected vertical request. It still hands
        // back smoothly near physical release, preventing the old
        // filtered-zero cliff without spending recoil/downward authority.
        const float coupled = downward
            ? 0.0f
            : coupling(intent_axis, orthogonal_intent_axis) * evidence;
        // Correction is a semantic D edit, not an override of actuator weight.
        // One continuous activity controls both owned and carried gestures.
        const float released = config_.use_gamepad_intent_for_arbitration
            ? 1.0f - manual_weight
            : release(intent_axis);
        const float target_weight = released + (1.0f - released) * coupled;
        const float cooperative = std::clamp(
            retained_axis +
                (desired_axis - retained_axis) * target_weight,
            -1.0f,
            1.0f);
        // Once a fresh BodyLock observation says the target lies in the
        // AI proposal's direction, retaining old opposing manual work is
        // a response delay, not cooperation. D corrections and explicit
        // exits have already been interpreted upstream. Use the existing
        // settle radius as a continuous position-ownership envelope so
        // the target takes over quickly outside center without creating a
        // new distance/magnitude gate or strengthening cue-only control.
        const float control_error = vertical
            ? -input.target_error_px.y
            : input.target_error_px.x;
        const bool fresh_position_owner = input.fresh_observation &&
            !input.cue_continuation && !intentional_correction &&
            std::isfinite(control_error) &&
            desired_axis * control_error > 0.0f;
        if (!fresh_position_owner) return cooperative;
        const float position_weight = smoothstep(
            std::fabs(control_error) / target_settle_radius) * evidence;
        return std::clamp(
            cooperative +
                (desired_axis - cooperative) * position_weight,
            -1.0f,
            1.0f);
    };

    auto output = finite_or_zero({
        solve_axis(
            manual.x, intent_manual.x, intent_manual.y, ai.x, false,
            coupling_weight, release_weight),
        solve_axis(
            manual.y, intent_manual.y, intent_manual.x, ai.y, true,
            coupling_weight, release_weight),
    });
    if (config_.use_gamepad_intent_for_arbitration) {
        // Changing the source of the same target cannot reclaim an axis the
        // player is still using to leave it. Release uses the same axis weight.
        const auto yield_to_pull = [&](float assisted, float manual_output, float pull,
                                       float activity, float departure) {
            if (!input.cue_continuation && departure == 0.f) return assisted;
            const float correction = assisted - manual_output;
            if (activity == 0.f || pull * correction >= 0.f) return assisted;
            const float assist_share = std::max(0.f, 1.f - activity / std::fabs(pull));
            return manual_output + correction * assist_share;
        };
        output.x = yield_to_pull(output.x, manual.x, intent_manual.x, input.manual_axis_activity.x, transfer_direction_.x);
        output.y = yield_to_pull(output.y, manual.y, intent_manual.y, input.manual_axis_activity.y, transfer_direction_.y);
    }
    return output;
}

}  // namespace controller_native
