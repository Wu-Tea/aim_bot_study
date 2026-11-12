#include "incident_fixture_support.h"
#include "test_support/native_test_registry.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <random>
#include <stdexcept>
#include <string>

namespace {

using controller_native::ControllerVisionSnapshot;
using controller_native::GamepadRuntimeConfig;
using controller_native::NativeGamepadController;
using controller_native::PhysicalGamepadState;

constexpr float kCenterX = 320.0f;
constexpr float kCenterY = 256.0f;
constexpr float kBodyHeight = 140.0f;
constexpr float kBodyWidth = 56.0f;
constexpr float kAimHeightRatio = 0.365f;

controller_native::incident_fixture::TargetSpec target_spec(
    std::uint64_t observation_id,
    std::uint64_t selector_generation,
    bool fire_authority = true) {
    return {
        kCenterX,
        kCenterY,
        kBodyWidth,
        kBodyHeight,
        kAimHeightRatio,
        observation_id,
        selector_generation,
        true,
        false,
        fire_authority,
    };
}

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

void require_near(float actual, float expected, float tolerance,
                  const std::string& message) {
    if (!std::isfinite(actual) || std::fabs(actual - expected) > tolerance) {
        throw std::runtime_error(message);
    }
}

GamepadRuntimeConfig current_config() {
    return controller_native::incident_fixture::base_config(50.0f, 180.0f);
}

PhysicalGamepadState physical_input(
    float right_x = 0.0f,
    float right_y = 0.0f,
    bool aiming = true) {
    auto physical = controller_native::incident_fixture::ads_input(
        right_x, right_y);
    physical.left_trigger = aiming ? 1.0f : 0.0f;
    return physical;
}

pipeline_contract::VisionCandidateSnapshot candidate(
    std::uint64_t id,
    float dx,
    float dy) {
    return controller_native::incident_fixture::observed_candidate(
        target_spec(id, 0), dx, dy);
}

ControllerVisionSnapshot observed_snapshot(
    std::uint64_t frame_id,
    double now,
    float dx,
    float dy,
    std::uint64_t observation_id,
    std::uint64_t selector_generation,
    bool selector_changed = false,
    bool fire_requested = false) {
    auto snapshot = controller_native::incident_fixture::observed_snapshot(
        target_spec(observation_id, selector_generation),
        frame_id,
        now,
        dx,
        dy,
        selector_changed);
    snapshot.state.auto_fire_requested = fire_requested;
    return snapshot;
}

void add_alternative(
    ControllerVisionSnapshot& snapshot,
    std::uint64_t observation_id,
    float dx,
    float dy = 0.0f) {
    snapshot.candidates.push_back(candidate(observation_id, dx, dy));
}

ControllerVisionSnapshot empty_snapshot(std::uint64_t frame_id, double now) {
    return controller_native::incident_fixture::empty_snapshot(
        target_spec(0, 0, false), frame_id, now);
}

ControllerVisionSnapshot cue_snapshot(
    std::uint64_t frame_id,
    double now,
    float dx,
    float dy,
    std::uint64_t selector_generation) {
    return controller_native::incident_fixture::cue_snapshot(
        target_spec(0, selector_generation, false),
        frame_id,
        now,
        dx,
        dy);
}

void require_finite_unit_output(
    const controller_native::GamepadOutputState& output,
    const std::string& context) {
    require(std::isfinite(output.right_x) && std::isfinite(output.right_y),
            context + ": non-finite right stick");
    require(std::fabs(output.right_x) <= 1.0f + 1.0e-6f &&
                std::fabs(output.right_y) <= 1.0f + 1.0e-6f,
            context + ": right stick exceeded unit bounds");
}

void test_no_target_is_physical_passthrough() {
    double now = 10.0;
    NativeGamepadController controller(current_config(), &now);
    const auto physical = physical_input(0.42f, -0.31f);
    const auto output = controller.build_output(physical);

    require_near(output.right_x, physical.right_x, 1.0e-6f,
                 "no target changed physical X");
    require_near(output.right_y, physical.right_y, 1.0e-6f,
                 "no target changed physical Y");
    require(controller.last_target_plan().target_id == 0,
            "no-target tick created target ownership");
    const auto& components = controller.last_output_components();
    require(components.assist_control_phase == "manual" &&
                components.manual_passthrough_x &&
                components.manual_passthrough_y,
            "no-target tick did not stay in manual passthrough");
}

void test_gamepad_deadzone_is_shared_by_intent_and_final_arbitration() {
    for (bool bodylock : {false, true}) {
        double now = 10.0;
        auto config = current_config();
        config.tracker.max_observation_age_ms = 1000.0f;
        config.ai_aim.ads_completion_fresh_frames = bodylock ? 1 : 1000;
        NativeGamepadController controller(config, &now);
        for (int tick = 0; tick < 6; ++tick) {
            controller.submit_vision_snapshot(observed_snapshot(
                tick + 1, now, tick < 3 ? 0.0f : 35.0f,
                tick < 3 ? 0.0f : 35.0f, 911, 19));
            (void)controller.build_output(physical_input());
            now += 0.005;
        }
        require(controller.last_target_plan().mode == (bodylock
            ? pipeline_contract::ControlMode::BodyLockFollow
            : pipeline_contract::ControlMode::AdsAcquire),
            "shared deadzone fixture must exercise both ADS and BodyLock");
        for (float value : {-0.15f, -0.149f, -0.08f, -0.05f, -0.0274f,
                            0.012f, 0.05f, 0.08f, 0.149f, 0.15f}) {
            now += 0.001;
            const auto output = controller.build_output(physical_input(value, -value));
            const auto& d = controller.last_output_components();
            require(d.filtered_manual_stick.x == 0 && d.filtered_manual_stick.y == 0 &&
                    !d.manual_correction_x && !d.manual_correction_y,
                    "arbitration-deadzone input must not create a new AI intent");
            require(std::fabs(d.shaped_assist_stick.x) > 0.01f &&
                    std::fabs(d.shaped_assist_stick.y) > 0.01f,
                    "shared deadzone fixture needs material AI on both axes");
            require_near(output.right_x, d.shaped_assist_stick.x, 1.0e-6f,
                         "AI-neutral X must not regain authority in final arbitration");
            require_near(output.right_y, d.shaped_assist_stick.y, 1.0e-6f,
                         "AI-neutral Y must not regain authority in final arbitration");
        }
        now += 0.001;
        const auto released = controller.build_output(physical_input(0.012f, -0.012f, false));
        require(released.right_x == 0.012f && released.right_y == -0.012f,
                "ADS release must restore raw jitter in the same tick");
    }
}

void test_source_point_reaches_native_output() {
    double now = 12.0;
    NativeGamepadController controller(current_config(), &now);
    auto snapshot = observed_snapshot(1, now, 0, 52, 1201, 71);
    auto& c = snapshot.candidates[0];
    const auto source = c.aim_point_px;
    c.has_aim_region = true;
    c.aim_region_source = pipeline_contract::AimRegionSource::VisionGeometry;
    c.aim_region_px = {source.x - 16.8f, source.y - 36, 33.6f, 72};
    controller.submit_vision_snapshot(snapshot);
    const auto output = controller.build_output(physical_input());
    const auto first = controller.last_target_plan();
    require(first.target_id != 0 && first.direct_person_observation &&
        first.mode == pipeline_contract::ControlMode::AdsAcquire,
        "fresh upper acquisition never reached native ADS output");
    require_near(first.source_aim_px.y, source.y, .001f,
        "native adapter changed source point");
    require_near(first.aim_px.y, source.y, .001f,
        "gamepad acquisition changed the source chest reference");
    require(controller.last_output_components().desired_point_source == "vision_default",
        "telemetry mislabeled the source-owned desired point");
    require_finite_unit_output(output, "approach acquisition");
    require(output.right_y < 0,
        "upper approach must still move downward toward the selected torso point");
    now += .001;
    (void)controller.build_output(physical_input());
    require_near(controller.last_target_plan().aim_px.y, first.aim_px.y, .001f,
        "native no-source tick recentered the chosen point");
    now += .001;
    const auto released = controller.build_output(physical_input(0, 0, false));
    require_finite_unit_output(released, "approach scope release");
    require_near(released.right_y, 0, .0001f,
        "automatic point selection retained actuation after scope release");
}

void test_centered_motion_demand_retains_ai_authority() {
    controller_native::AssistControlStateMachine state_machine;
    controller_native::AssistControlStateMachineInput input;
    input.activation = pipeline_contract::AssistActivation::Engaged;
    input.target_authoritative = true;
    input.fresh_observation = true;
    input.target_id = 1001;
    input.selector_target_generation = 61;
    input.now_seconds = 15.0;
    input.target_error_px = {8.0f, -8.0f};
    input.ai_stick = {0.15f, -0.12f};

    const auto approach = state_machine.update(input);
    const bool trigger_established =
        !approach.manual_passthrough_x &&
        !approach.manual_passthrough_y &&
        std::fabs(approach.stick.x) > 1.0e-4f &&
        std::fabs(approach.stick.y) > 1.0e-4f;

    // A centered moving target still has a non-zero shaped motion proposal.
    // This models left-stick strafing with no physical right-stick input.
    input.now_seconds += 0.005;
    input.target_error_px = {0.25f, -0.25f};
    input.manual_stick = {};
    input.ai_stick = {0.08f, -0.06f};
    const auto centered_motion = state_machine.update(input);

    const int retained_motion_axes =
        (!centered_motion.manual_passthrough_x &&
         std::fabs(centered_motion.stick.x - input.ai_stick.x) <= 1.0e-6f
            ? 1 : 0) +
        (!centered_motion.manual_passthrough_y &&
         std::fabs(centered_motion.stick.y - input.ai_stick.y) <= 1.0e-6f
            ? 1 : 0);

    // Counterfactual: once the shaped AI proposal is genuinely idle, centered
    // tracking must still return both axes to physical manual input.
    input.now_seconds += 0.005;
    input.manual_stick = {0.12f, -0.14f};
    input.ai_stick = {};
    const auto centered_idle = state_machine.update(input);
    const bool idle_counterfactual =
        centered_idle.manual_passthrough_x &&
        centered_idle.manual_passthrough_y &&
        std::fabs(centered_idle.stick.x - input.manual_stick.x) <= 1.0e-6f &&
        std::fabs(centered_idle.stick.y - input.manual_stick.y) <= 1.0e-6f;

    std::cout << "[CenteredMotionAuthority] trigger="
              << (trigger_established ? 1 : 0)
              << " retained_motion_axes=" << retained_motion_axes
              << " centered_output=(" << centered_motion.stick.x << ","
              << centered_motion.stick.y << ") idle_counterfactual="
              << (idle_counterfactual ? 1 : 0) << "\n";

    if (!trigger_established || retained_motion_axes != 2 ||
        !idle_counterfactual) {
        throw std::runtime_error(
            "centered-motion continuity failed: trigger=" +
            std::to_string(trigger_established ? 1 : 0) +
            " retained_motion_axes=" +
            std::to_string(retained_motion_axes) +
            " centered_output=(" +
            std::to_string(centered_motion.stick.x) + "," +
            std::to_string(centered_motion.stick.y) + ") passthrough=(" +
            std::to_string(centered_motion.manual_passthrough_x ? 1 : 0) +
            "," +
            std::to_string(centered_motion.manual_passthrough_y ? 1 : 0) +
            ") idle_counterfactual=" +
            std::to_string(idle_counterfactual ? 1 : 0));
    }
}

void test_valid_point_correction_is_interpreted_not_passthrough() {
    controller_native::AssistControlStateMachine state_machine;
    controller_native::AssistControlStateMachineInput input;
    input.activation = pipeline_contract::AssistActivation::Engaged;
    input.target_authoritative = true;
    input.fresh_observation = true;
    input.target_id = 1002;
    input.selector_target_generation = 62;
    input.now_seconds = 16.0;
    input.target_error_px = {0.0f, 12.0f};
    input.manual_stick = {0.0f, -0.70f};
    input.filtered_manual_stick = input.manual_stick;
    input.ai_stick = {0.0f, -0.20f};
    input.manual_correction_y = true;

    const auto corrected = state_machine.update(input);
    require_near(
        corrected.stick.y,
        input.manual_stick.y,
        1.0e-6f,
        "stronger aligned D correction was reduced by the AI proposal");
    require(corrected.manual_correction_y,
            "valid D correction lost its semantic authority tag");
    require(corrected.manual_passthrough_y,
            "a stronger native correction should need no AI residual");
}

void test_track_uses_ai_as_total_fill_but_opposition_is_native() {
    controller_native::AssistControlStateMachine state_machine;
    controller_native::AssistControlStateMachineInput input;
    input.activation = pipeline_contract::AssistActivation::Engaged;
    input.target_authoritative = true;
    input.fresh_observation = true;
    input.target_id = 1003;
    input.selector_target_generation = 63;
    input.now_seconds = 17.0;
    input.target_error_px = {60.0f, 0.0f};
    input.manual_stick = {0.05f, 0.0f};
    input.filtered_manual_stick = input.manual_stick;
    input.ai_stick = {0.40f, 0.0f};
    input.manual_correction_x = true;

    const auto aligned = state_machine.update(input);
    require_near(aligned.stick.x, 0.40f, 1.0e-6f,
                 "aligned micro input removed the AI fill");
    require(aligned.manual_correction_x && !aligned.manual_passthrough_x,
            "aligned micro input lost its D-correction semantics");

    input.now_seconds += 0.005;
    input.manual_stick.x = -0.05f;
    input.filtered_manual_stick.x = -0.05f;
    const auto opposing = state_machine.update(input);
    require_near(opposing.stick.x, -0.05f, 1.0e-6f,
                 "opposing micro input did not receive native authority");

    input.now_seconds += 0.005;
    input.manual_stick.x = 0.55f;
    input.filtered_manual_stick.x = 0.55f;
    const auto stronger_manual = state_machine.update(input);
    require_near(stronger_manual.stick.x, 0.55f, 1.0e-6f,
                 "stronger aligned manual input was reduced to the AI proposal");
}

void test_bodylock_cancellation_is_confidence_bounded_and_never_reverses() {
    controller_native::AssistControlStateMachine state_machine;
    controller_native::AssistControlStateMachineInput input;
    input.activation = pipeline_contract::AssistActivation::Engaged;
    input.target_authoritative = true;
    input.fresh_observation = true;
    input.target_id = 1051;
    input.selector_target_generation = 65;
    input.now_seconds = 17.35;
    input.mode = pipeline_contract::ControlMode::BodyLockFollow;
    input.visual_authority = 1.0f;
    input.manual_stick = {-0.20f, 0.0f};
    input.filtered_manual_stick = input.manual_stick;
    input.ai_stick = {0.40f, 0.0f};

    const auto clear_enemy = state_machine.update(input);
    require_near(clear_enemy.stick.x, -0.13f, 1.0e-6f,
                 "clear-enemy cancellation exceeded the 35 percent budget");
    require(clear_enemy.stick.x < 0.0f,
            "AI cancellation reversed the user's horizontal direction");

    input.now_seconds += 0.005;
    input.visual_authority = 0.45f;
    const auto uncertain = state_machine.update(input);
    require_near(uncertain.stick.x, input.manual_stick.x, 1.0e-6f,
                 "uncertain target evidence cancelled manual input");

    input.now_seconds += 0.005;
    input.visual_authority = 1.0f;
    input.mode = pipeline_contract::ControlMode::AdsAcquire;
    const auto ads = state_machine.update(input);
    require_near(ads.stick.x, input.ai_stick.x, 1.0e-6f,
                 "ADS did not preserve the target-owned total proposal");
    require(ads.stick.x > 0.0f,
            "ADS let wrong-way manual input reverse target positioning");
}

void test_downward_manual_has_more_authority_and_fire_is_native() {
    controller_native::AssistControlStateMachine state_machine;
    controller_native::AssistControlStateMachineInput input;
    input.activation = pipeline_contract::AssistActivation::Engaged;
    input.target_authoritative = true;
    input.fresh_observation = true;
    input.target_id = 1052;
    input.selector_target_generation = 66;
    input.now_seconds = 17.40;
    input.mode = pipeline_contract::ControlMode::BodyLockFollow;
    input.visual_authority = 1.0f;
    input.manual_stick = {0.0f, -0.20f};
    input.filtered_manual_stick = input.manual_stick;
    input.ai_stick = {0.0f, 0.40f};

    const auto not_firing = state_machine.update(input);
    require_near(not_firing.stick.y, -0.18f, 1.0e-6f,
                 "downward input did not retain its 90 percent authority");
    require(not_firing.stick.y < 0.0f,
            "AI cancellation reversed downward manual input");

    input.now_seconds += 0.005;
    input.firing = true;
    const auto firing = state_machine.update(input);
    require_near(firing.stick.y, input.manual_stick.y, 1.0e-6f,
                 "firing recoil pull-down did not receive native authority");
}

void test_recoil_is_an_independent_final_stage_output() {
    double now = 17.45;
    auto config = current_config();
    config.recoil.enabled = true;
    config.recoil.selection_log_enabled = false;
    config.recoil.profile_playback_enabled = false;
    config.recoil.feedback_amount = 0.20f;
    NativeGamepadController controller(config, &now);

    auto physical = physical_input();
    physical.right_trigger = 1.0f;
    const auto neutral = controller.build_output(physical);
    require_near(controller.last_output_components().recoil_stick.y,
                 -0.20f, 1.0e-6f,
                 "neutral manual changed independent recoil output");
    require_near(neutral.right_y, -0.20f, 1.0e-6f,
                 "neutral manual did not receive the full recoil output");

    now += 0.005;
    physical.right_y = -0.14f;
    const auto manual_pull = controller.build_output(physical);
    require_near(controller.last_output_components().recoil_stick.y,
                 -0.20f, 1.0e-6f,
                 "manual pull spent independent recoil output");
    require_near(manual_pull.right_y, -0.34f, 1.0e-6f,
                 "manual pull and independent recoil did not stack");

    now += 0.005;
    physical.right_y = -0.26f;
    const auto stronger_manual = controller.build_output(physical);
    require_near(controller.last_output_components().recoil_stick.y,
                 -0.20f, 1.0e-6f,
                 "recoil-pull classification spent independent recoil output");
    require(controller.last_output_components().operation_class == "recoil_pull",
            "strong downward firing input did not exercise recoil-pull classification");
    require_near(stronger_manual.right_y, -0.46f, 1.0e-6f,
                 "strong manual pull and independent recoil did not stack");

    double target_now = 17.45;
    NativeGamepadController target_controller(
        config, &target_now);
    target_controller.submit_vision_snapshot(observed_snapshot(
        1, target_now, 0.0f, -32.0f, 81, 5));
    auto target_physical = physical_input(0.0f, -0.0118f);
    target_physical.right_trigger = 1.0f;
    const auto target_output = target_controller.build_output(target_physical);
    const auto& target_components = target_controller.last_output_components();
    require(target_controller.last_target_plan().target_id != 0,
            "target fixture did not establish target authority");
    require(std::fabs(
                target_components.before_recoil_stick.y -
                target_physical.right_y) > 0.01f,
            "target fixture did not exercise target-owned vertical output");
    require_near(target_components.recoil_stick.y, -0.20f, 1.0e-6f,
                 "target-owned output changed independent recoil");
    require_near(
        target_output.right_y,
        std::clamp(target_components.before_recoil_stick.y - 0.20f,
                   -1.0f, 1.0f),
        1.0e-6f,
        "recoil was not applied after target/manual output composition");
}

void test_track_cooperates_per_axis_without_spending_downward_authority() {
    controller_native::AssistControlStateMachine state_machine;
    controller_native::AssistControlStateMachineInput input;
    input.activation = pipeline_contract::AssistActivation::Engaged;
    input.target_authoritative = true;
    input.fresh_observation = true;
    input.target_id = 1004;
    input.selector_target_generation = 64;
    input.now_seconds = 17.25;
    input.target_error_px = {60.0f, 20.0f};
    input.mode = pipeline_contract::ControlMode::BodyLockFollow;
    input.visual_authority = 1.0f;
    input.manual_stick = {0.20f, -0.03f};
    input.filtered_manual_stick = input.manual_stick;
    input.ai_stick = {0.35f, 0.10f};
    input.manual_correction_x = true;
    input.manual_correction_y = true;

    const auto diagonal = state_machine.update(input);
    const float full_dot =
        input.filtered_manual_stick.x * input.ai_stick.x +
        input.filtered_manual_stick.y * input.ai_stick.y;
    require(full_dot > 0.0f &&
                input.filtered_manual_stick.y * input.ai_stick.y < 0.0f,
            "diagonal fixture did not exercise one opposite component");
    require_near(diagonal.stick.x, input.ai_stick.x, 1.0e-6f,
                 "compatible horizontal input did not receive AI fill");
    require_near(diagonal.stick.y, -0.027f, 1.0e-6f,
                 "opposing vertical AI exceeded protected downward budget");
    require(diagonal.stick.y < 0.0f,
            "horizontal agreement reversed the user's downward axis");

    input.now_seconds += 0.005;
    input.manual_stick = {-0.20f, -0.10f};
    input.filtered_manual_stick = input.manual_stick;
    const auto opposing = state_machine.update(input);
    require_near(opposing.stick.x, -0.13f, 1.0e-6f,
                 "horizontal cancellation exceeded bounded budget");
    require_near(opposing.stick.y, -0.09f, 1.0e-6f,
                 "downward cancellation exceeded protected budget");
}

void test_capture_brakes_alignment_but_allows_opposing_escape() {
    controller_native::AssistControlStateMachine state_machine;
    controller_native::AssistControlStateMachineInput input;
    input.activation = pipeline_contract::AssistActivation::Engaged;
    input.target_authoritative = true;
    input.fresh_observation = true;
    input.target_id = 1101;
    input.selector_target_generation = 70;
    input.now_seconds = 17.5;
    input.target_error_px = {40.0f, 0.0f};
    input.ai_stick = {0.30f, 0.0f};
    (void)state_machine.update(input);

    input.now_seconds += 0.005;
    input.manual_exit_requested = true;
    input.manual_stick = {0.90f, 0.0f};
    input.filtered_manual_stick = input.manual_stick;
    const auto seek = state_machine.update(input);
    require(seek.phase == controller_native::AssistControlPhase::HandoverSeek,
            "manual exit did not enter handover seek");

    input.now_seconds += 0.005;
    input.manual_exit_requested = false;
    input.target_id = 1102;
    input.selector_target_generation = 71;
    input.manual_stick = {-0.05f, 0.0f};
    input.filtered_manual_stick = input.manual_stick;
    input.manual_correction_x = true;
    const auto capture_opposition = state_machine.update(input);
    require(capture_opposition.phase ==
                controller_native::AssistControlPhase::Capture &&
                capture_opposition.handover_braking,
            "replacement did not enter bounded capture");
    require_near(capture_opposition.stick.x, -0.05f, 1.0e-6f,
                 "capture braking blocked opposing native escape");
}

void test_small_filtered_input_preserves_d_and_manual_authority() {
    double now = 18.0;
    auto config = current_config();
    // The source stays centered; accepted manual input acts at arbitration.
    config.tracker.max_observation_age_ms = 1000.0f;
    NativeGamepadController controller(config, &now);
    controller.submit_vision_snapshot(observed_snapshot(
        1, now, 0.0f, 0.0f, 91, 6));
    (void)controller.build_output(physical_input());
    const auto before = controller.last_target_plan();

    // Five-percent input has no intent authority. Accepted input in the
    // 15%-30% band affects output without editing the anatomical reference.
    now += 0.005;
    (void)controller.build_output(physical_input(0.05f, 0.0f));
    require_near(controller.last_target_plan().desired_point_normalized.x,
                 before.desired_point_normalized.x, 1.0e-6f,
                 "AI target editing must ignore five-percent physical input");
    require(!controller.last_output_components().manual_correction_x,
            "ignored physical input must not create a correction gesture");
    constexpr float accepted_input = 0.251f;
    now += 0.005;
    const auto output = controller.build_output(physical_input(accepted_input, 0.0f));
    const auto after = controller.last_target_plan();
    const auto& components = controller.last_output_components();

    require(after.target_id == before.target_id && after.target_id != 0,
            "micro correction changed target ownership");
    require(after.desired_point_normalized.x ==
                before.desired_point_normalized.x,
            "accepted manual input edited the anatomical point");
    require(components.manual_correction_x,
            "micro input lost its axis correction flag");
    // Centered source produces no AI motion. The unchanged 15%-30%
    // authority band must still let this accepted manual input affect output.
    const float t = (accepted_input - .15f) / (.30f - .15f);
    const float expected_manual_output = accepted_input * t*t*(3.f-2.f*t);
    require_near(output.right_x, expected_manual_output, 1.0e-5f,
                 "manual correction lost its configured per-axis authority");
    require_near(components.ai_aim_stick.x, 0.f, 1.0e-6f,
                 "manual input manufactured AI target error");
}

void test_correction_release_preserves_source_point() {
    double now = 19.0;
    auto config = current_config();
    config.tracker.max_observation_age_ms = 1000.0f;
    config.ai_aim.desired_point_traversal_ms = 100.0f;
    NativeGamepadController controller(config, &now);
    controller.submit_vision_snapshot(observed_snapshot(
        1, now, 0.0f, 0.0f, 92, 7));
    (void)controller.build_output(physical_input());
    const auto initial = controller.last_target_plan();

    for (int tick = 0; tick < 4; ++tick) {
        now += 0.005;
        (void)controller.build_output(physical_input(0.0f, -0.40f));
    }
    const auto corrected = controller.last_target_plan();
    require(corrected.manual_correction_y &&
                corrected.desired_point_normalized.y ==
                    initial.desired_point_normalized.y,
            "downward correction changed the source point or lost manual authority");

    now += 0.005;
    const auto released_output = controller.build_output(physical_input());
    const auto released = controller.last_target_plan();
    const auto& components = controller.last_output_components();

    require(released.target_id == corrected.target_id &&
                released.target_id != 0,
            "stick release detached the current target");
    // Manual authority never changes the gamepad anatomical reference.
    require(released.desired_point_normalized.y == initial.desired_point_normalized.y,
            "release changed the source point");
    require(released.desired_point_source ==
                pipeline_contract::DesiredPointSource::VisionDefault,
            "stick release changed source ownership of D");
    require(!components.manual_correction_y,
            "neutral stick remained tagged as a manual correction");
    require(released_output.right_y <= 1.0e-4f,
            "neutral centered source produced unwanted upward authority");
}

void test_fresh_target_has_one_current_plan_and_one_output_owner() {
    double now = 20.0;
    NativeGamepadController controller(current_config(), &now);
    controller.submit_vision_snapshot(observed_snapshot(
        1, now, 64.0f, -18.0f, 101, 7));
    const auto output = controller.build_output(physical_input());
    const auto plan = controller.last_target_plan();
    const auto components = controller.last_output_components();

    require(plan.target_id != 0 &&
                plan.source_frame_id == 1 &&
                plan.source_observation_id == 101,
            "fresh selected observation did not become the current target plan");
    require(plan.lifecycle == pipeline_contract::TargetLifecycle::Observed &&
                plan.mode == pipeline_contract::ControlMode::AdsAcquire &&
                pipeline_contract::valid(plan),
            "fresh target produced an invalid current plan");
    require(std::hypot(
                components.requested_assist_stick.x,
                components.requested_assist_stick.y) > 1.0e-4f,
            "fresh target produced no solver request");
    require(components.assist_control_phase == "track",
            "direct solver bypassed the common final authority arbiter");
    require_near(
        components.final_stick.x,
        output.right_x,
        1.0e-6f,
        "diagnostics and delivered X disagree");
    require_near(
        components.final_stick.y,
        output.right_y,
        1.0e-6f,
        "diagnostics and delivered Y disagree");
    require_finite_unit_output(output, "fresh target");
}

void test_controller_tick_without_source_does_not_project_observation() {
    double now = 30.0;
    NativeGamepadController controller(current_config(), &now);
    controller.submit_vision_snapshot(observed_snapshot(
        1, now, 48.0f, 12.0f, 201, 11));
    (void)controller.build_output(physical_input());
    const auto source_plan = controller.last_target_plan();

    now += 0.001;
    const auto output = controller.build_output(physical_input());
    const auto replay_tick = controller.last_target_plan();

    require(replay_tick.target_id == source_plan.target_id &&
                replay_tick.source_frame_id == source_plan.source_frame_id,
            "controller-only tick changed source ownership");
    require(replay_tick.source_observation_id == 0,
            "controller-only tick fabricated a fresh observation id");
    require_near(replay_tick.aim_px.x, source_plan.aim_px.x, 1.0e-6f,
                 "controller-only tick projected target X");
    require_near(replay_tick.aim_px.y, source_plan.aim_px.y, 1.0e-6f,
                 "controller-only tick projected target Y");
    require_near(replay_tick.velocity_px_per_sec.x,
                 source_plan.velocity_px_per_sec.x, 1.0e-6f,
                 "controller-only tick updated source velocity");
    require(!replay_tick.source_decision_available,
            "controller-only tick fabricated a source decision");
    require_finite_unit_output(output, "controller-only tick");
}

void test_fresh_no_target_removes_authority_immediately() {
    double now = 40.0;
    NativeGamepadController controller(current_config(), &now);
    controller.submit_vision_snapshot(observed_snapshot(
        1, now, 52.0f, 0.0f, 301, 15));
    (void)controller.build_output(physical_input());
    require(controller.last_target_plan().target_id != 0,
            "fixture did not establish target ownership");

    now += 0.005;
    controller.submit_vision_snapshot(empty_snapshot(2, now));
    const auto physical = physical_input(-0.37f, 0.24f);
    const auto output = controller.build_output(physical);
    const auto& plan = controller.last_target_plan();

    require(plan.target_id == 0 && plan.aim_authority == 0.0f &&
                plan.mode == pipeline_contract::ControlMode::Manual,
            "fresh no-selection frame retained generic aim authority");
    require_near(output.right_x, physical.right_x, 1.0e-6f,
                 "fresh no-target did not restore physical X");
    require_near(output.right_y, physical.right_y, 1.0e-6f,
                 "fresh no-target did not restore physical Y");
}

void test_non_cue_target_without_candidates_fails_closed() {
    double now = 45.0;
    NativeGamepadController controller(current_config(), &now);
    controller.submit_vision_snapshot(observed_snapshot(
        1, now, 52.0f, 0.0f, 351, 18));
    (void)controller.build_output(physical_input());
    require(controller.last_target_plan().target_id != 0,
            "fixture did not establish target ownership");

    now += 0.005;
    auto inconsistent = observed_snapshot(
        2, now, 20.0f, -8.0f, 352, 18);
    inconsistent.candidates.clear();
    controller.submit_vision_snapshot(inconsistent);
    const auto physical = physical_input(-0.31f, 0.19f);
    const auto output = controller.build_output(physical);
    const auto& plan = controller.last_target_plan();

    require(plan.target_id == 0 && plan.aim_authority == 0.0f &&
                plan.mode == pipeline_contract::ControlMode::Manual,
            "non-cue flattened target state created a controller candidate");
    require_near(output.right_x, physical.right_x, 1.0e-6f,
                 "fail-closed target mismatch did not restore physical X");
    require_near(output.right_y, physical.right_y, 1.0e-6f,
                 "fail-closed target mismatch did not restore physical Y");
}

void test_unpaired_cue_acquisition_and_person_transition() {
    for(int length:{20,400})for(int shift:{-50,-20,20,50}) {
        double now=60.0;
        NativeGamepadController controller(current_config(),&now);
        for(int i=0;i<length;++i) {
            auto cue=cue_snapshot(i+1,now,float(shift+i%3),-20.f,31);
            cue.state.target_tier="cue_unpaired";cue.state.has_body_box=false;
            cue.state.body_x1=cue.state.body_x2=cue.state.body_y1=cue.state.body_y2=0;
            cue.state.has_aim_region=true;
            cue.state.aim_region_x1=cue.state.target_x-3;cue.state.aim_region_x2=cue.state.target_x+3;
            cue.state.aim_region_y1=cue.state.target_y-3;cue.state.aim_region_y2=cue.state.target_y+3;
            cue.selector_target_changed=i==0;
            controller.submit_vision_snapshot(cue);
            auto output=controller.build_output(physical_input());const auto& plan=controller.last_target_plan();
            require(plan.target_id!=0&&plan.cue_continuation&&plan.aim_authority>0,"explicit unpaired cue must acquire through the complete control chain");
            require(plan.normalized_size==0&&!plan.fire_authority&&!output.rb,"cue point must not invent body or fire authority");
            require_near(plan.source_aim_px.y,236,1e-4f,"controller must preserve selector offset point");
            require_finite_unit_output(output,"unpaired cue acquisition");now+=.005;
        }
        controller.submit_vision_snapshot(observed_snapshot(length+1,now,float(shift),10.f,701,31));
        controller.build_output(physical_input());
        require(controller.last_target_plan().normalized_size>0&&!controller.last_target_plan().cue_continuation,"returning body must replace cue point geometry");
        require_near(controller.last_target_plan().velocity_px_per_sec.y,0,1e-5f,
            "cue-to-person geometry correction must not become measured target velocity");
        now+=.005;controller.submit_vision_snapshot(empty_snapshot(length+2,now));
        auto manual=physical_input(.2f,-.3f);auto output=controller.build_output(manual);
        require(controller.last_target_plan().aim_authority==0,"fresh absence must remove authority");
        require_near(output.right_x,manual.right_x,1e-6f,"raw X passthrough after cue loss");
        require_near(output.right_y,manual.right_y,1e-6f,"raw Y passthrough after cue loss");
    }
}

void test_cue_continuation_is_same_generation_aim_only_evidence() {
    double now = 50.0;
    auto config = current_config();
    config.ai_aim.cue_hold_body_lock_force_scale = 0.35f;
    NativeGamepadController controller(config, &now);
    controller.submit_vision_snapshot(observed_snapshot(
        1, now, 42.0f, 0.0f, 401, 21));
    (void)controller.build_output(physical_input());
    const auto observed = controller.last_target_plan();

    now += 0.005;
    controller.submit_vision_snapshot(cue_snapshot(
        2, now, 25.0f, -12.0f, 21));
    const auto cue_output = controller.build_output(physical_input());
    const auto cue = controller.last_target_plan();

    require(cue.target_id == observed.target_id && cue.cue_continuation,
            "same-generation cue did not continue the owned target");
    require(cue.source_observation_id == 0 &&
                cue.mode == pipeline_contract::ControlMode::AdsAcquire &&
                cue.aim_authority >= 0.999f &&
                std::fabs(cue.aim_authority - observed.aim_authority) <= 1.0e-5f,
            "same-generation cue changed admitted ADS authority");
    require(!cue.fire_authority && !cue.fire_requested && !cue_output.rb,
            "cue continuation acquired synthetic fire authority");

    double cue_only_now = 51.0;
    NativeGamepadController cue_only(config, &cue_only_now);
    cue_only.submit_vision_snapshot(cue_snapshot(
        1, cue_only_now, 20.0f, 0.0f, 21));
    (void)cue_only.build_output(physical_input());
    require(cue_only.last_target_plan().target_id == 0,
            "cue acquired a target without prior person ownership");

    now += 0.005;
    controller.submit_vision_snapshot(cue_snapshot(
        3, now, 20.0f, 0.0f, 22));
    (void)controller.build_output(physical_input());
    require(controller.last_target_plan().target_id == 0,
            "wrong-generation cue retained the prior target");
}

void test_current_cue_recovers_after_controller_source_expiry() {
    // Recorded Nov 12: selector generation 953 survived a cue gap, while the
    // controller's 40 ms source deadline expired just before its return.
    for (unsigned seed : {121126u, 52837u, 104729u, 731u})
    for (int duration : {40, 600})
    for (int gap_ms : {45, 65, 120}) for (bool settled : {false, true}) {
        std::mt19937 rng(seed);
        double now = 50.;
        auto config = current_config();
        config.tracker.max_observation_age_ms = 40;
        config.ai_aim.normalized_assist_parameters = true;
        config.ai_aim.ads_completion_fresh_frames = settled ? 1 : 1000;
        NativeGamepadController controller(config, &now);
        std::uint64_t frame = 0;
        for (int tick = 0; tick < 20; ++tick) {
            now += .005;
            controller.submit_vision_snapshot(observed_snapshot(++frame, now, 0, 0, frame, 953));
            (void)controller.build_output(physical_input());
        }
        const auto acquisition = controller.last_target_plan().target_acquisition_id;
        for (int tick = 0; tick < gap_ms; ++tick) {
            now += .001;
            if (tick % 5 == 0) {
                auto miss = empty_snapshot(++frame, now);
                miss.selector_target_generation = 953;
                controller.submit_vision_snapshot(miss);
            }
            (void)controller.build_output(physical_input());
        }
        require(controller.last_target_plan().target_id == 0, "source expiry must still stop stale assistance");
        now += .005;
        controller.submit_vision_snapshot(cue_snapshot(++frame, now, 18, -8, 953));
        (void)controller.build_output(physical_input());
        const auto recovered = controller.last_target_plan();
        require(recovered.target_id && recovered.cue_continuation && recovered.aim_authority > 0,
            "fresh selector-owned cue must recover aim after controller source expiry");
        require(!recovered.fire_authority && recovered.source_observation_id == 0,
            "recovery cannot invent a person or fire authority");
        require(recovered.target_acquisition_id == acquisition &&
                recovered.mode == pipeline_contract::ControlMode::BodyLockFollow,
            "source recovery cannot mint another ADS snap");
        float neutral_work = 0;
        for (int tick = 0; tick < duration; ++tick) {
            now += .005;
            const float dx = 15+float(rng()%8), dy = -8-float(rng()%4);
            controller.submit_vision_snapshot(cue_snapshot(++frame, now, dx, dy, 953));
            const int phase = tick%40;
            const float manual_x = phase<10 ? 0.f : phase<20 ? .45f : phase<30 ? -.45f : 0.f;
            const float manual_y = phase<10 ? 0.f : phase<20 ? -.55f : phase<30 ? .55f : 0.f;
            const auto out = controller.build_output(physical_input(manual_x,manual_y));
            const auto& plan = controller.last_target_plan();
            require(plan.target_id && plan.aim_authority>0 && plan.cue_continuation,
                "current cue cannot lose assistance after recovery");
            require_near(plan.source_aim_px.x,320+dx,.001f,"manual correction changed source anatomy X");
            require_near(plan.source_aim_px.y,256+dy,.001f,"manual correction changed source anatomy Y");
            if(manual_x) require(out.right_x*manual_x >= manual_x*manual_x-1e-5f,
                "cue hold resisted deliberate X correction or reversal");
            if(manual_y) require(out.right_y*manual_y >= manual_y*manual_y-1e-5f,
                "cue hold resisted deliberate Y correction or reversal");
            if(!manual_x) neutral_work += std::abs(out.right_x);
            require_finite_unit_output(out,"recovered cue manual cooperation");
            controller.observe_delivered_output(out,true,now);
        }
        require(neutral_work>.01f,"uncertain geometry must not disable attraction at neutral input");
    }
}

void test_cue_recovery_preserves_source_and_manual_boundaries() {
    for (int variant=0;variant<9;++variant) {
        double now=70.;auto config=current_config();
        config.tracker.max_observation_age_ms=40;
        config.ai_aim.normalized_assist_parameters=true;
        NativeGamepadController c(config,&now);
        c.submit_vision_snapshot(observed_snapshot(1,now,20,0,1,953));
        c.build_output(physical_input());
        for(int tick=1;tick<=60;++tick) {
            now+=.001;
            auto miss=empty_snapshot(tick+1,now);miss.selector_target_generation=953;
            c.submit_vision_snapshot(miss);c.build_output(physical_input());
        }
        require(!c.last_target_plan().target_id,"fixture must expire old control ownership");
        now+=.005;
        if(variant==7)c.reset();
        if(variant==8) {
            c.submit_vision_snapshot(observed_snapshot(100,now,-20,0,100,954,true));
            c.build_output(physical_input());now+=.005;
        }
        auto cue=cue_snapshot(101,now,variant==4?300.f:18.f,-8,variant==1?954:953);
        if(variant==2)cue.selector_target_changed=true;
        if(variant==3){cue.capture_time_seconds=now-.05;cue.state.observed_at_seconds=now-.05;}
        if(variant==5){cue.enemy_cue_current=false;cue.state.enemy_cue_current=false;}
        c.submit_vision_snapshot(cue);
        const auto out=c.build_output(physical_input(.45f,-.55f,variant!=6));
        if(variant==0)require(c.last_target_plan().cue_continuation,"valid current cue must recover");
        else require(!c.last_target_plan().cue_continuation,"invalid or replaced cue must not regain old ownership");
        require(out.right_x>=.45f-1e-5f&&out.right_y<=-.55f+1e-5f,
            "recovery boundary must preserve deliberate manual direction");
    }
}


void test_cue_continuation_ignores_unselected_detection_clutter() {
    for (unsigned clutter : {1u, 3u, 40u}) {
        double now = 10.;
        auto config = current_config();
        config.tracker.max_observation_age_ms = 40;
        config.ai_aim.normalized_assist_parameters = true;
        NativeGamepadController reference(config, &now), with_clutter(config, &now);
        const auto manual = physical_input(.30f, 0);
        for (unsigned tick = 0; tick < 110; ++tick) {
            now = 10. + tick * .001;
            if (tick % 5 == 0) {
                auto source = tick < 40
                    ? observed_snapshot(tick+1, now, 20, -3, tick+1, 71)
                    : cue_snapshot(tick+1, now, 20, -3, 71);
                reference.submit_vision_snapshot(source);
                if (tick >= 40) {
                    for (unsigned n = 0; n < clutter; ++n) {
                        auto rejected = candidate(900+n, -140, 60);
                        rejected.has_aim_point = false;
                        rejected.confidence = .34f;
                        source.candidates.push_back(rejected);
                    }
                }
                with_clutter.submit_vision_snapshot(source);
            }
            const auto a = reference.build_output(manual);
            const auto b = with_clutter.build_output(manual);
            const auto& p = with_clutter.last_target_plan();
            if (tick >= 40) {
                require(p.cue_continuation && !p.observation_gap,
                        "unselected detection blocked current cue evidence");
                require(p.target_id == reference.last_target_plan().target_id &&
                        p.source_observation_id == 0 && !p.direct_person_observation,
                        "cue inherited a detector identity");
                require_near(p.aim_authority, reference.last_target_plan().aim_authority, 1e-6f,
                             "diagnostic clutter changed original cue authority");
                require_near(p.source_aim_px.x, p.aim_px.x, 1e-6f, "manual moved cue chest X");
                require_near(p.source_aim_px.y, p.aim_px.y, 1e-6f, "manual moved cue chest Y");
                require(!p.fire_authority && !p.fire_requested && !b.rb,
                        "cue gained fire permission");
            }
            require_near(a.right_x, b.right_x, 1e-6f, "clutter changed 30% manual cooperation X");
            require_near(a.right_y, b.right_y, 1e-6f, "clutter changed manual cooperation Y");
            reference.observe_delivered_output(a, true, now);
            with_clutter.observe_delivered_output(b, true, now);
        }
        // Genuine missing evidence still expires from its original capture.
        // The last accepted cue was at tick 105; none of these misses renew it.
        for (unsigned tick = 110; tick <= 150; ++tick) {
            now = 10. + tick * .001;
            if (tick % 5 == 0) {
                auto missing = empty_snapshot(tick+1, now);
                missing.selector_target_generation = 71;
                with_clutter.submit_vision_snapshot(missing);
            }
            const auto out = with_clutter.build_output(manual);
            const auto& plan = with_clutter.last_target_plan();
            if (tick >= 138) {
                require(plan.aim_authority == 0 && !plan.fire_authority,
                        "fresh cue fix extended missing-source permission beyond 32 ms");
                require_near(out.right_x, .30f, 1e-6f,
                             "expired target continued suppressing manual input");
            }
            if (tick >= 146) require(plan.target_id == 0,
                                     "missing cue kept identity past 40 ms");
            with_clutter.observe_delivered_output(out, true, now);
        }
    }
}

void test_cue_clutter_does_not_bypass_identity_or_freshness() {
    for (unsigned variant = 0; variant < 6; ++variant) {
        double now = 20.;
        auto config = current_config();
        config.tracker.max_observation_age_ms = 40;
        config.ai_aim.normalized_assist_parameters = true;
        NativeGamepadController c(config, &now);
        if (variant != 0) {
            c.submit_vision_snapshot(observed_snapshot(1, now, 20, 0, 10, 71));
            c.build_output(physical_input(.30f));
        }
        now += .005;
        auto cue = cue_snapshot(2, now, 20, 0, variant == 1 ? 72 : 71);
        if (variant == 2) cue.selector_target_changed = true;
        if (variant == 3) { cue.capture_time_seconds = now-.050; cue.state.observed_at_seconds = now-.050; }
        if (variant == 4) { cue.state.has_body_box = false; cue.state.body_x2=cue.state.body_x1; }
        if (variant == 5) cue.state.aim_authority = false;
        add_alternative(cue, 999, 25);
        c.submit_vision_snapshot(cue);
        c.build_output(physical_input(.30f));
        require(!c.last_target_plan().cue_continuation,
                "invalid cue gained ownership through an unselected detection");
        require(c.last_target_plan().source_observation_id != 999,
                "unselected detector candidate became authoritative");
    }
}

void test_boundary_qualified_handover_releases_then_captures() {
    double now = 60.0;
    auto config = current_config();
    // Handover-seek is a retained legacy controller phase.
    config.tracker.max_observation_age_ms = 1000.0f;
    config.ai_aim.desired_point_traversal_ms = 40.0f;
    config.ai_aim.desired_point_boundary_exit_ms = 50.0f;
    NativeGamepadController controller(config, &now);
    auto first = observed_snapshot(1, now, -52.0f, 0.0f, 501, 31);
    add_alternative(first, 502, 58.0f);
    controller.submit_vision_snapshot(first);
    (void)controller.build_output(physical_input());
    const auto old_target_id = controller.last_target_plan().target_id;
    const auto old_acquisition_id =
        controller.last_target_plan().target_acquisition_id;
    require(old_target_id != 0 &&
                controller.last_target_plan().ads_candidate_count == 2,
            "boundary handover fixture did not establish two-target ownership");

    const auto initial_d = controller.last_target_plan().desired_point_normalized.x;
    now += 0.005;
    (void)controller.build_output(physical_input(0.90f, 0.0f));
    require(!controller.last_output_components().handover_requested,
            "ordinary in-region direction was misread as an immediate handover");
    require(controller.last_target_plan().desired_point_normalized.x == initial_d,
            "manual exit gesture edited the anatomical point");

    controller_native::GamepadOutputState seek_output;
    controller_native::NativeControllerOutputComponents seek_components;
    bool reached_handover = false;
    for (int tick = 0; tick < 80; ++tick) {
        now += 0.005;
        seek_output = controller.build_output(physical_input(0.90f, 0.0f));
        seek_components = controller.last_output_components();
        if (seek_components.handover_requested) {
            reached_handover = true;
            break;
        }
    }
    require(reached_handover,
            "sustained pressure beyond R did not request bounded handover");
    require(seek_components.assist_control_phase == "handover_seek" &&
                seek_components.handover_requested,
            "boundary-qualified intent did not enter handover seek");
    require_near(seek_output.right_x, 0.90f, 1.0e-5f,
                 "handover seek kept steering toward the old target");

    now += 0.005;
    auto replacement = observed_snapshot(
        2, now, 35.0f, 0.0f, 602, 32, true);
    add_alternative(replacement, 601, -48.0f);
    controller.submit_vision_snapshot(replacement);
    const auto capture_output = controller.build_output(
        physical_input(0.90f, 0.0f));
    const auto replacement_plan = controller.last_target_plan();
    const auto capture_components = controller.last_output_components();
    require(replacement_plan.target_id != 0 &&
                replacement_plan.target_id != old_target_id &&
                replacement_plan.selector_target_generation == 32,
            "next fresh selector generation did not replace the target");
    require(capture_components.assist_control_phase == "capture" &&
                capture_components.handover_braking,
            "confirmed replacement did not enter bounded capture braking");
    require(replacement_plan.mode ==
                pipeline_contract::ControlMode::BodyLockFollow &&
                !replacement_plan.ads_acquisition_active &&
                replacement_plan.target_acquisition_id == old_acquisition_id,
            "held-LT handover minted a second ADS snap");
    require_near(capture_output.right_x, 0.90f, 1.0e-5f,
                 "BodyLock handover did not retain compatible manual motion");

    for (std::uint64_t frame = 3; frame <= 4; ++frame) {
        now += 0.005;
        auto centered = observed_snapshot(
            frame, now, 0.0f, 0.0f, 600 + frame, 32);
        add_alternative(centered, 700 + frame, -55.0f);
        controller.submit_vision_snapshot(centered);
        (void)controller.build_output(physical_input());
    }
    now += 0.001;
    const auto micro_output = controller.build_output(
        physical_input(0.251f, 0.0f));
    const auto& settled = controller.last_output_components();
    require(settled.assist_control_phase == "track" &&
                settled.manual_correction_x,
            "settled replacement did not interpret micro input as D correction");
    require(micro_output.right_x > 0.0f && micro_output.right_x <= 1.0f,
            "settled BodyLock D correction opposed compatible manual motion");
}

void test_strong_outward_transfer_releases_old_target_within_one_ads_window() {
    double now = 65.0;
    auto config = current_config();
    // Manual region-exit arbitration belongs to the legacy rollback path.
    config.tracker.max_observation_age_ms = 1000.0f;
    NativeGamepadController controller(config, &now);
    auto first = observed_snapshot(1, now, 0.0f, 0.0f, 801, 41);
    add_alternative(first, 802, 90.0f);
    controller.submit_vision_snapshot(first);
    (void)controller.build_output(physical_input());

    bool released = false;
    constexpr int kTicksWithin160Ms = 32;
    for (int tick = 0; tick < kTicksWithin160Ms; ++tick) {
        now += 0.005;
        const auto output = controller.build_output(
            physical_input(0.95f, 0.0f));
        if (controller.last_output_components().handover_requested) {
            released = true;
            require_near(output.right_x, 0.95f, 1.0e-5f,
                         "handover seek did not fully release the old target");
            break;
        }
    }
    require(released,
            "strong sustained region-exit gesture kept old-target authority beyond 160ms");
}

void test_autofire_requires_fresh_observed_authority_and_preserves_physical_fire() {
    double now = 70.0;
    auto config = current_config();
    config.ai_aim.auto_fire_ready_frames = 2;
    NativeGamepadController controller(config, &now);

    bool synthetic_fire_seen = false;
    for (std::uint64_t frame = 1; frame <= 3; ++frame) {
        controller.submit_vision_snapshot(observed_snapshot(
            frame, now, 0.0f, 0.0f, 800 + frame, 41, false, true));
        const auto output = controller.build_output(physical_input());
        synthetic_fire_seen = synthetic_fire_seen || output.rb;
        now += 0.005;
    }
    require(synthetic_fire_seen,
            "fresh observed target never reached configured AutoFire readiness");

    controller.submit_vision_snapshot(cue_snapshot(
        4, now, 0.0f, 0.0f, 41));
    const auto cue_output = controller.build_output(physical_input());
    require(!cue_output.rb &&
                !controller.last_output_components().auto_fire_active,
            "aim-only cue continued synthetic fire");

    now += 0.001;
    auto manual_fire = physical_input();
    manual_fire.rb = true;
    const auto physical_fire_output = controller.build_output(manual_fire);
    require(physical_fire_output.rb,
            "AutoFire safety path cleared the physical fire button");
}

void test_current_chain_outputs_remain_finite_and_bounded() {
    double now = 80.0;
    NativeGamepadController controller(current_config(), &now);
    for (std::uint64_t frame = 1; frame <= 200; ++frame) {
        const float phase = static_cast<float>(frame) * 0.13f;
        const float dx = std::sin(phase) * 120.0f;
        const float dy = std::cos(phase * 0.7f) * 70.0f;
        controller.submit_vision_snapshot(observed_snapshot(
            frame, now, dx, dy, 900 + frame, 51));
        const auto output = controller.build_output(physical_input(
            std::sin(phase * 0.4f) * 0.18f,
            std::cos(phase * 0.5f) * 0.18f));
        require_finite_unit_output(output, "bounded sequence");
        require(pipeline_contract::valid(controller.last_target_plan()),
                "bounded sequence emitted invalid plan data");
        now += 0.005;
    }
}

}  // namespace

namespace {

void test_decision_clock_accepts_capture_after_input_sample() {
    for (const double capture : {0.998, 1.002}) {
        double now = 1.0;
        NativeGamepadController controller(current_config(), &now);
        const auto& sample = controller.begin_tick(physical_input(), 1);
        auto snapshot = observed_snapshot(1, capture, 20.0f, 0.0f, 41, 7);
        snapshot.ready_time_seconds = 1.005;
        now = 1.006;
        controller.submit_vision_snapshot(snapshot);
        const auto output = controller.build_output_from_sampled_input();
        require(controller.last_target_plan().target_id != 0,
                "a capture completed after input sampling lost target authority");
        require(output.right_x > 0.0f,
                "fresh post-sample capture did not produce same-tick correction");
        require(controller.last_acquisition_trace().plan_decision_ns >= 1'006'000'000ull,
                "plan decision time precedes actual consumption");
        require(sample.now_seconds == 1.0,
                "decision clock overwrote the physical input event time");
        now += 0.001;
        const auto released = controller.build_output(physical_input(0, 0, false));
        require_near(released.right_x, 0.0f, 1e-6f,
                     "decision clock change retained authority after physical release");
    }
}

void test_decision_clock_still_rejects_stale_and_future_capture() {
    for (const double capture : {0.900, 1.010}) {
        double now = 1.0;
        NativeGamepadController controller(current_config(), &now);
        controller.begin_tick(physical_input(), 1);
        controller.submit_vision_snapshot(
            observed_snapshot(1, capture, 20.0f, 0.0f, 41, 7));
        now = 1.006;
        controller.build_output_from_sampled_input();
        require(controller.last_target_plan().target_id == 0,
                "invalid source time acquired target authority");
    }
}

void test_production_recoil_never_opens_retired_profile_paths() {
    auto config = current_config();
    config.recoil.enabled = true;
    config.recoil.profile_playback_enabled = true;
    config.recoil.native_recognizer_enabled = true;
    config.recoil.feedback_amount = 0.23f;
    // A regular source file is deliberately not a profile directory. The
    // retired implementation tries to enumerate it during construction.
    config.recoil.profile_directory = __FILE__;
    config.recoil.calibration_directory = __FILE__;
    config.recoil.recognizer_state_path = __FILE__;
    double now = 1.0;
    NativeGamepadController controller(config, &now);
    auto physical = physical_input(0, 0, false);
    physical.right_trigger = 1.0f;
    for (int tick = 0; tick < 100; ++tick) {
        now += 0.001;
        controller.build_output(physical);
        require_near(controller.last_output_components().recoil_stick.y,
                     -0.23f, 1e-6f, "retired profile changed live recoil output");
    }
    physical.right_trigger = 0.0f;
    now += 0.001;
    controller.build_output(physical);
    require_near(controller.last_output_components().recoil_stick.y, 0.0f,
                 1e-6f, "recoil remained active after effective fire ended");
}

}  // namespace

void register_target_pipeline_integration_tests(
    native_test::Registry& registry) {
    registry.add_case("BaseEndToEnd", "carried_bodylock_bounded_brake", [] {
        controller_native::AssistControlStateMachineConfig config;
        config.use_gamepad_intent_for_arbitration = true;
        controller_native::AssistControlStateMachine machine(config);
        controller_native::AssistControlStateMachineInput in;
        in.activation = pipeline_contract::AssistActivation::Engaged;
        in.target_authoritative = in.fresh_observation = true;
        in.target_id = in.selector_target_generation = 1;
        in.mode = pipeline_contract::ControlMode::BodyLockFollow;
        in.visual_authority = 1;
        in.manual_stick = in.filtered_manual_stick = {.6f, 0};
        in.manual_axis_activity = {1, 0};
        in.carried_acquisition_x = true;
        in.ai_stick = {-.2f, 0};
        in.target_error_px = {4, 0};
        (void)machine.update(in);
        in.target_error_px = {-4, 0};
        const auto out = machine.update(in);
        require(out.stick.x > 0 && out.stick.x < .6f && out.stick.x >= .39f-1e-6f,
            "carried overshoot must allow bounded braking without reversing strong manual");
    });
    registry.add_case("BaseEndToEnd", "selected_person_survives_candidate_capacity", [] {
        const auto capacity = pipeline_contract::kMaxVisionCandidates;
        for (bool held : {false,true})
        for (std::size_t selected_index : {std::size_t(0),capacity-1,capacity,capacity+20})
        for (int rejected = 0; rejected < 4; ++rejected) {
            auto config = current_config();
            double now = 10;
            NativeGamepadController controller(config,&now);
            if (held) {
                controller.submit_vision_snapshot(observed_snapshot(1,now,10,0,999,7));
                controller.build_output(physical_input());
                now += .005;
            }
            auto snapshot = observed_snapshot(2,now,20,0,999,7);
            snapshot.enemy_cue_current = snapshot.enemy_identity_confirmed = true;
            auto chosen = snapshot.candidates.front();
            chosen.color_classified = chosen.has_cue_point = true;
            chosen.cue_score = 1;
            chosen.is_friendly = rejected == 1;
            chosen.valid = rejected != 2;
            chosen.has_aim_point = rejected != 3;
            snapshot.candidates.clear();
            for (std::size_t i = 0; i < capacity+21; ++i) {
                auto clutter = candidate(i+1,80,0);
                clutter.has_aim_point = false; // Vision selected only 999.
                snapshot.candidates.push_back(i == selected_index ? chosen : clutter);
            }
            controller.submit_vision_snapshot(snapshot);
            const auto output = controller.build_output(physical_input());
            const auto& plan = controller.last_target_plan();
            if (rejected == 0) {
                require(plan.direct_person_observation && plan.source_observation_id == 999 &&
                    plan.aim_authority > 0 && output.right_x > 0,
                    "fresh selected person lost at bounded candidate transport; index="+std::to_string(selected_index));
                require_near(plan.error_px.x,20.f,.001f,"current selected geometry must reach the solver");
            } else {
                require(!plan.direct_person_observation && plan.aim_authority == 0,
                    "capacity preservation must not admit an invalid or friendly selected person");
            }
        }
    });
    registry.add_case("BaseEndToEnd", "source_point_reaches_native_output", test_source_point_reaches_native_output);
    registry.add_case("BaseEndToEnd", "no_target_is_physical_passthrough", test_no_target_is_physical_passthrough);
    registry.add_case("BaseEndToEnd", "gamepad_shared_arbitration_deadzone", test_gamepad_deadzone_is_shared_by_intent_and_final_arbitration);
    registry.add_case("BaseEndToEnd", "centered_motion_retains_ai_authority", test_centered_motion_demand_retains_ai_authority);
    registry.add_case("BaseEndToEnd", "valid_point_correction_is_interpreted", test_valid_point_correction_is_interpreted_not_passthrough);
    registry.add_case("BaseEndToEnd", "track_uses_ai_total_and_native_opposition", test_track_uses_ai_as_total_fill_but_opposition_is_native);
    registry.add_case("BaseEndToEnd", "bodylock_cancellation_is_bounded", test_bodylock_cancellation_is_confidence_bounded_and_never_reverses);
    registry.add_case("BaseEndToEnd", "downward_manual_and_fire_are_native", test_downward_manual_has_more_authority_and_fire_is_native);
    registry.add_case("BaseEndToEnd", "recoil_is_independent_final_stage", test_recoil_is_an_independent_final_stage_output);
    registry.add_case("BaseEndToEnd", "decision_clock_accepts_post_sample_capture", test_decision_clock_accepts_capture_after_input_sample);
    registry.add_case("BaseEndToEnd", "decision_clock_rejects_invalid_capture", test_decision_clock_still_rejects_stale_and_future_capture);
    registry.add_case("BaseEndToEnd", "production_recoil_ignores_retired_paths", test_production_recoil_never_opens_retired_profile_paths);
    registry.add_case("BaseEndToEnd", "track_cooperates_per_axis", test_track_cooperates_per_axis_without_spending_downward_authority);
    registry.add_case("BaseEndToEnd", "capture_brakes_alignment_allows_escape", test_capture_brakes_alignment_but_allows_opposing_escape);
    registry.add_case("BaseEndToEnd", "small_filtered_input_has_no_second_deadzone", test_small_filtered_input_preserves_d_and_manual_authority);
    registry.add_case("BaseEndToEnd", "correction_release_preserves_source_point", test_correction_release_preserves_source_point);
    registry.add_case("BaseEndToEnd", "fresh_target_has_one_plan_and_output_owner", test_fresh_target_has_one_current_plan_and_one_output_owner);
    registry.add_case("BaseEndToEnd", "source_gap_does_not_project_observation", test_controller_tick_without_source_does_not_project_observation);
    registry.add_case("BaseEndToEnd", "fresh_no_target_removes_authority", test_fresh_no_target_removes_authority_immediately);
    registry.add_case("BaseEndToEnd", "non_cue_without_candidates_fails_closed", test_non_cue_target_without_candidates_fails_closed);
    registry.add_case("BaseEndToEnd", "cue_continuation_is_same_generation_aim_only", test_cue_continuation_is_same_generation_aim_only_evidence);
    registry.add_case("BaseEndToEnd", "current_cue_recovers_after_source_expiry", test_current_cue_recovers_after_controller_source_expiry);
    registry.add_case("BaseEndToEnd", "cue_recovery_source_manual_boundaries", test_cue_recovery_preserves_source_and_manual_boundaries);
    registry.add_case("BaseEndToEnd", "unpaired_cue_acquisition_and_person_transition", test_unpaired_cue_acquisition_and_person_transition);
    registry.add_case("BaseEndToEnd", "cue_ignores_unselected_clutter", test_cue_continuation_ignores_unselected_detection_clutter);
    registry.add_case("BaseEndToEnd", "cue_clutter_preserves_boundaries", test_cue_clutter_does_not_bypass_identity_or_freshness);
    registry.add_case("BaseEndToEnd", "boundary_handover_releases_then_captures", test_boundary_qualified_handover_releases_then_captures);
    registry.add_case("BaseEndToEnd", "strong_outward_transfer_releases_old_target", test_strong_outward_transfer_releases_old_target_within_one_ads_window);
    registry.add_case("BaseEndToEnd", "autofire_requires_fresh_authority", test_autofire_requires_fresh_observed_authority_and_preserves_physical_fire);
    registry.add_case("BaseEndToEnd", "current_chain_is_finite_and_bounded", test_current_chain_outputs_remain_finite_and_bounded);
}
