#include "aim_dynamics_shaper.h"
#include "bodylock_follow_controller.h"
#include "ads_acquisition_controller.h"
#include "test_support/native_test_registry.h"

#include <cmath>
#include <deque>
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <random>
#include <vector>

namespace {

void require_true(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

bool near(float left, float right, float tolerance = 0.0001f) {
    return std::fabs(left - right) <= tolerance;
}

pipeline_contract::TargetPlan active_plan(float error_x, float error_y) {
    pipeline_contract::TargetPlan plan;
    plan.target_id = 1;
    plan.position_response_radius_px = 150.f;
    plan.mode = pipeline_contract::ControlMode::BodyLockFollow;
    plan.lifecycle = pipeline_contract::TargetLifecycle::Observed;
    plan.error_px = {error_x, error_y};
    plan.aim_authority = 1.0f;
    plan.reliability = 1.0f;
    plan.response_scale = 500.0f;
    plan.response_confidence = 1.0f;
    return plan;
}

void test_inactive_plan_is_neutral() {
    controller_native::BodylockFollowController controller;
    pipeline_contract::TargetPlan plan;
    const auto output = controller.compute(plan);
    require_true(near(output.x, 0.0f) && near(output.y, 0.0f),
                 "inactive plan must produce no target proposal");
}

void test_current_error_owns_position_proposal() {
    controller_native::BodylockFollowController controller;
    const auto right = controller.compute(active_plan(24.0f, 0.0f));
    const auto below = controller.compute(active_plan(0.0f, 24.0f));
    require_true(right.x > 0.0f && near(right.y, 0.0f),
                 "right-side source point must request right stick");
    require_true(below.y < 0.0f && near(below.x, 0.0f),
                 "screen-down source point must request negative stick Y");
}

void test_cue_lifecycle_uses_same_source_owned_solve() {
    controller_native::BodylockFollowController controller;
    auto observed = active_plan(18.0f, -12.0f);
    auto cue = observed;
    cue.lifecycle = pipeline_contract::TargetLifecycle::CueContinuation;
    const auto observed_output = controller.compute(observed);
    const auto cue_output = controller.compute(cue);
    require_true(near(observed_output.x, cue_output.x) &&
                     near(observed_output.y, cue_output.y),
                 "BodyLock must not maintain fresh/non-fresh alternate solves");
}

void test_motion_cannot_reverse_current_position_axis() {
    controller_native::BodylockFollowController controller;
    auto plan = active_plan(-10.0f, 0.0f);
    plan.error_rate_px_per_sec = {260.0f, 120.0f};
    const auto output = controller.compute_detailed(plan);
    require_true(output.radial_motion_bound_applied,
                 "opposing motion must exercise the current-position bound");
    require_true(output.constraint_reason ==
                     controller_native::ResponseModelConstraintReason::
                         PositionRadialMotionBound,
                 "position-motion bound must expose its single-path reason");
    require_true(output.stick.x < 0.0f,
                 "motion metadata must not reverse a material current error");
    require_true(near(output.effective_motion_stick.y, 0.0f),
                 "unconfirmed screen rate cannot own a centered orthogonal axis");
}

void test_orthogonal_motion_cannot_mask_bodylock_axis_reversal() {
    controller_native::BodylockFollowController controller;
    auto plan = active_plan(-7.5f, -18.5f);
    plan.error_rate_px_per_sec = {190.0f, -250.0f};
    const auto output = controller.compute_detailed(plan);
    const float vector_dot =
        output.position_stick.x * output.motion_stick.x +
        output.position_stick.y * output.motion_stick.y;

    require_true(output.position_stick.x * output.motion_stick.x < 0.0f,
                 "fixture must contain an X position-motion conflict");
    require_true(vector_dot > 0.0f,
                 "orthogonal motion must mask the old vector-wide conflict test");
    require_true(output.radial_motion_bound_applied,
                 "BodyLock must constrain the conflict on the affected axis");
    require_true(output.stick.x * output.position_stick.x >= 0.0f,
                 "BodyLock output must preserve the current X error direction");
    require_true(near(output.effective_motion_stick.y, output.motion_stick.y),
                 "BodyLock must retain compatible orthogonal feed-forward");
}

void test_force_envelope_remains_bounded() {
    controller_native::BodylockFollowControllerConfig config;
    config.max_force_x = 0.30f;
    config.max_force_y = 0.20f;
    controller_native::BodylockFollowController controller(config);
    const auto output = controller.compute(active_plan(300.0f, 300.0f));
    const float ellipse = std::hypot(output.x / 0.30f, output.y / 0.20f);
    require_true(ellipse <= 1.0001f,
                 "BodyLock target proposal must stay inside its force ellipse");
}

void test_aligned_target_motion_replaces_screen_relative_hint() {
    controller_native::BodylockFollowController controller;
    auto plan = active_plan(0.0f, 0.0f);
    plan.error_rate_px_per_sec = {0.0f, 0.0f};
    plan.bodylock_target_motion_px_per_sec = {200.0f, 0.0f};
    plan.bodylock_target_motion_confidence = 0.8f;
    plan.bodylock_target_motion_valid = true;
    const auto output = controller.compute_detailed(plan);
    require_true(near(output.error_rate_px_per_sec.x, 200.0f),
                 "BodyLock must expose the aligned target-motion demand");
    require_true(near(output.motion_stick.x, 0.4f),
                 "target motion must be a full sustaining total, not a 0.72 hint");
}

// Log-derived local invariant, not a replay of the recorded game/plant.
// Freeze before the production repair: continuous work through e=0, nonzero
// sustaining demand, and no centered work from untrusted screen-rate noise.
void test_center_crossing_incident(const native_test::TestContext& context) {
    float maximum_crossing_step = 0.0f;
    float minimum_sustaining_ratio = 1.0f;
    float maximum_untrusted_jitter = 0.0f;
    float maximum_static_jitter = 0.0f;
    int crossings = 0;
    int far_position_controls = 0;
    int reversal_controls = 0;
    int lifecycle_controls = 0;
    int zero_motion_controls = 0;
    std::filesystem::create_directories(context.artifact_directory);
    std::ofstream report(context.artifact_path("bodylock-center-crossing.json"));
    report << std::setprecision(9) << "{\n\"samples\":[";
    bool first = true;
    for (const bool dynamic : {false, true}) {
        controller_native::BodylockFollowControllerConfig config;
        config.max_force_x = 0.60f;
        config.max_force_y = 0.66f;
        config.feedback_range_x_px = config.feedback_range_y_px = 24.0f;
        config.feedforward_gain = 0.72f;
        config.response_curve.algorithm = dynamic
            ? controller_native::AimResponseCurveAlgorithm::CodDynamicLegacyLut
            : controller_native::AimResponseCurveAlgorithm::Linear;
        controller_native::BodylockFollowController controller(config);
        for (const bool y_axis : {false, true}) {
            const auto axis = [y_axis](pipeline_contract::Vec2f value) {
                return y_axis ? -value.y : value.x; // screen coordinate
            };
            // The historical jitter threshold describes camera work. Compare
            // normalized response so a larger nonlinear inverse stick is not
            // mistaken for a larger camera disturbance.
            const auto camera_axis = [&](pipeline_contract::Vec2f stick) {
                return axis(controller_native::forward_aim_response_curve(stick, config.response_curve));
            };
            for (const float direction : {-1.0f, 1.0f}) {
                for (const float authority : {0.65f, 1.0f}) {
                    auto plan = active_plan(0.0f, 0.0f);
                    plan.selector_target_generation = 340;
                    plan.physical_ads_epoch = 148;
                    plan.direct_person_observation = true;
                    plan.aim_authority = authority;
                    plan.bodylock_target_motion_valid = true;
                    plan.bodylock_target_motion_confidence = 0.8f;
                    plan.bodylock_target_motion_px_per_sec = y_axis
                        ? pipeline_contract::Vec2f{0.0f, direction * 100.0f}
                        : pipeline_contract::Vec2f{direction * 100.0f, 0.0f};
                    const auto set_error = [&](float value) {
                        plan.error_px = y_axis
                            ? pipeline_contract::Vec2f{0.0f, value}
                            : pipeline_contract::Vec2f{value, 0.0f};
                    };
                    const float centered = camera_axis(controller.compute(plan));
                    require_true(centered * direction > 0.01f,
                        "trigger requires nonzero sustaining work at center");
                    float previous = 0.0f;
                    bool have_previous = false;
                    for (const float error : {-0.001f, 0.0f, 0.001f}) {
                        set_error(error);
                        const auto result = controller.compute_detailed(plan);
                        require_true(error == 0.0f || std::fabs(axis(result.position_stick)) > 1e-5f,
                            "nonzero probes must lie outside the known-bad exact-zero exception");
                        const float value = camera_axis(result.stick);
                        require_true(std::fabs(axis(result.motion_stick) - direction * 0.2f) < 1e-6f,
                            "trigger must hold total motion fixed on both sides of zero");
                        if (have_previous) maximum_crossing_step = std::max(
                            maximum_crossing_step, std::fabs(value - previous));
                        previous = value;
                        have_previous = true;
                        if (!first) report << ',';
                        first = false;
                        report << "{\"dynamic\":" << dynamic << ",\"y_axis\":" << y_axis
                               << ",\"direction\":" << direction << ",\"authority\":" << authority
                               << ",\"error\":" << error << ",\"request\":" << value << '}';
                    }
                    ++crossings;
                    for (const float error : {-1.0f, 0.0f, 1.0f}) {
                        set_error(error);
                        minimum_sustaining_ratio = std::min(minimum_sustaining_ratio,
                            camera_axis(controller.compute(plan)) / centered);
                    }
                    set_error(-direction * 20.0f);
                    if (camera_axis(controller.compute(plan)) * direction < 0.0f)
                        ++far_position_controls;
                    set_error(0.0f);
                    plan.bodylock_target_motion_px_per_sec = y_axis
                        ? pipeline_contract::Vec2f{0.0f, -direction * 100.0f}
                        : pipeline_contract::Vec2f{-direction * 100.0f, 0.0f};
                    if (camera_axis(controller.compute(plan)) * direction < -0.01f)
                        ++reversal_controls;
                    plan.lifecycle = pipeline_contract::TargetLifecycle::None;
                    if (camera_axis(controller.compute(plan)) == 0.0f)
                        ++lifecycle_controls;
                    plan.lifecycle = pipeline_contract::TargetLifecycle::Observed;
                    plan.bodylock_target_motion_px_per_sec = {};
                    if (camera_axis(controller.compute(plan)) == 0.0f)
                        ++zero_motion_controls;
                    plan.bodylock_target_motion_valid = false;
                    for (const float error : {-0.25f, 0.0f, 0.25f}) {
                        set_error(error);
                        plan.error_rate_px_per_sec = {};
                        maximum_static_jitter = std::max(maximum_static_jitter,
                            std::fabs(camera_axis(controller.compute(plan))));
                        // Screen-rate disturbance does not establish target velocity.
                        plan.error_rate_px_per_sec = y_axis
                            ? pipeline_contract::Vec2f{0.0f, direction * 100.0f}
                            : pipeline_contract::Vec2f{direction * 100.0f, 0.0f};
                        maximum_untrusted_jitter = std::max(maximum_untrusted_jitter,
                            std::fabs(camera_axis(controller.compute(plan))));
                    }
                }
            }
        }
    }
    const bool controls_valid = crossings == 16 && far_position_controls == 16 &&
        reversal_controls == 16 && lifecycle_controls == 16 && zero_motion_controls == 16;
    report << "],\n\"trigger_count\":" << crossings
           << ",\n\"counterfactuals_valid\":" << std::boolalpha << controls_valid
           << ",\n\"maximum_crossing_step\":" << maximum_crossing_step
           << ",\n\"minimum_sustaining_ratio\":" << minimum_sustaining_ratio
           << ",\n\"maximum_untrusted_jitter\":" << maximum_untrusted_jitter
           << ",\n\"maximum_static_jitter\":" << maximum_static_jitter << "\n}\n";
    report.close();
    require_true(controls_valid, "incident trigger and negative controls must execute");
    require_true(maximum_crossing_step <= 0.001f && minimum_sustaining_ratio >= 0.5f &&
                     maximum_untrusted_jitter <= 0.03f && maximum_static_jitter <= 0.03f,
                 "BodyLock crossing/noise contract failed; see measured incident artifact");
}


// Simulated camera position is ground truth here. Never infer traveled pixels from a live stick value.
void stationary_approach_directions(const native_test::TestContext& context) {
    using pipeline_contract::Vec2f;
    using namespace controller_native;
    std::ofstream report(context.artifact_path("stationary-approach.csv"));
    require_true(report.good(), "cannot open stationary approach report");
    report << "target_x,target_y,first_inside_ms,shortest_to_circle_px,path_to_circle_px,"
              "backward_projection_px,end_mean_error_px,end_reversals_x,end_reversals_y\n";
    constexpr float radius = 2.f;
    for (const Vec2f target : {Vec2f{30,0}, {-30,0}, {0,30}, {0,-30},
                               {18,24}, {-18,-24}, {-18,24}, {18,-24}}) {
        BodylockFollowControllerConfig config;
        config.range_position_response = true;
        config.response_time_x_seconds = config.response_time_y_seconds = .180f;
        config.max_force_x = config.max_force_y = .30f;
        config.minimum_position_stick = .20f;
        BodylockFollowController controller(config);
        AimDynamicsShaper shaper;
        auto plan = active_plan(target.x, target.y);
        plan.response_scale = 938;
        plan.position_arrival_radius_px = radius;
        plan.bodylock_target_motion_valid = true;
        struct Capture { int tick; Vec2f error; };
        std::deque<Capture> pending;
        std::vector<Vec2f> outputs(4000);
        Vec2f error = target, last_nonzero{};
        int next_capture = 0, capture_tick = -1, first_inside = -1;
        int reversals_x = 0, reversals_y = 0;
        double path = 0, backward = 0, end_error = 0;
        for (int tick = 0; tick < 4000; ++tick) {
            if (tick >= 24) {
                const auto stick = outputs[tick-24];
                const Vec2f step{stick.x * .938f, -stick.y * .938f};
                if (first_inside < 0) {
                    const float distance = std::hypot(error.x, error.y);
                    const float along = (step.x * error.x + step.y * error.y) / distance;
                    backward += std::max(0.f, -along);
                    path += std::hypot(step.x, step.y);
                }
                error.x -= step.x;
                error.y -= step.y;
                if (first_inside < 0 && std::hypot(error.x, error.y) <= radius) first_inside = tick;
            }
            if (tick * 90 >= next_capture * 1000) {
                pending.push_back({tick, error});
                ++next_capture;
            }
            while (!pending.empty() && pending.front().tick + 17 <= tick) {
                capture_tick = pending.front().tick;
                plan.error_px = pending.front().error;
                pending.pop_front();
            }
            if (capture_tick < 0) continue;
            plan.source_capture_age_ms = static_cast<float>(tick-capture_tick);
            const auto value = shaper.shape(controller.compute(plan), plan, .001f);
            const auto quantize = [](float v) {
                const float scale = v >= 0 ? 127.f : 128.f;
                return std::round(v * scale) / scale;
            };
            outputs[tick] = {quantize(value.x), quantize(value.y)};
            const auto output = outputs[tick];
            require_true(std::abs(output.x) <= .305f && std::abs(output.y) <= .305f &&
                         std::hypot(output.x, output.y) <= .306f,
                "delayed loop must respect the quantized output envelope");
            if (tick >= 3000) {
                end_error += std::hypot(error.x, error.y);
                if (output.x != 0) {
                    reversals_x += output.x * last_nonzero.x < 0;
                    last_nonzero.x = output.x;
                }
                if (output.y != 0) {
                    reversals_y += output.y * last_nonzero.y < 0;
                    last_nonzero.y = output.y;
                }
            }
        }
        const float shortest = std::hypot(target.x, target.y) - radius;
        report << target.x << ',' << target.y << ',' << first_inside << ',' << shortest << ','
               << path << ',' << backward << ',' << end_error / 1000 << ','
               << reversals_x << ',' << reversals_y << '\n';
        // Reference dev reaches the circle at 205 ms. Allow one 90 Hz capture interval.
        require_true(first_inside >= 0 && first_inside <= 217,
            "stationary acquisition missed the reference time plus one capture interval");
        // Allow the last full simulation step to land inside the circle. One output code
        // for one tick is the tolerance for cumulative backward travel before arrival.
        require_true(backward <= .938 / 127,
            "stationary acquisition moved away before first arrival");
        require_true(path <= shortest + .306 * .938,
            "stationary acquisition took a detour before first arrival");
        require_true(end_error / 1000 < radius && reversals_x <= 2 && reversals_y <= 2,
            "a stationary noiseless target must settle instead of sustained delay-induced oscillation");
    }
}

}  // namespace

void register_bodylock_follow_controller_tests(native_test::Registry& registry) {
    registry.add_case("BaseBodyLock", "sustaining_motion_uses_existing_budget_once", [] {
        using namespace controller_native;
        BodylockFollowControllerConfig config;
        config.range_position_response = true;
        config.minimum_position_stick = .5f;
        config.response_time_x_seconds = config.response_time_y_seconds = .1f;
        config.response_curve.algorithm = AimResponseCurveAlgorithm::Linear;
        auto plan = active_plan(0.f, 0.f);
        plan.aim_authority = .0736f;
        plan.reliability = .92f;
        plan.response_scale = 1000.f;
        plan.bodylock_target_motion_valid = true;
        plan.bodylock_target_motion_px_per_sec = {60.f, 0.f};
        const auto counterexample = BodylockFollowController(config).compute(plan);
        require_true(near(counterexample.x, .06f, 1e-6f),
            "budget-feasible 60px/s sustaining motion must deliver .06, not .004416");
        for (auto curve : {AimResponseCurveAlgorithm::Linear, AimResponseCurveAlgorithm::CodDynamicLegacyLut}) {
            config.response_curve.algorithm = curve;
            for (float authority : {0.f, .02f, .0736f, .22f, .92f}) {
                plan.aim_authority = authority;
                for (int angle = 0; angle < 32; ++angle) {
                    const float theta = angle * 6.283185307f / 32.f;
                    const pipeline_contract::Vec2f desired{authority*.8f*std::cos(theta), authority*.8f*std::sin(theta)};
                    const auto velocity = forward_aim_response_curve(desired, config.response_curve);
                    plan.bodylock_target_motion_px_per_sec = {velocity.x*1000.f, -velocity.y*1000.f};
                    // Use demands feasible under BOTH the original authority and force cap.
                    config.max_force_x = config.max_force_y = 1.f;
                    const auto output = BodylockFollowController(config).compute(plan);
                    require_true(near(output.x, desired.x, 2e-5f) && near(output.y, desired.y, 2e-5f),
                        "feasible centered 2D motion must survive identity gain and curve conversion");
                    plan.bodylock_target_motion_px_per_sec = {2000.f, -2000.f};
                    const auto capped = BodylockFollowController(config).compute(plan);
                    require_true(std::hypot(capped.x,capped.y) <= authority+1e-6f,
                        "sustaining demand must not raise the existing joint authority budget");
                }
            }
        }
        config.response_curve.algorithm = AimResponseCurveAlgorithm::Linear;
        plan.aim_authority = .0736f;
        plan.bodylock_target_motion_valid = false;
        plan.velocity_px_per_sec = {60.f, -20.f};
        const auto fallback = BodylockFollowController(config).compute(plan);
        require_true(fallback.x == 0.f && fallback.y == 0.f,
            "unqualified screen motion must not establish centered sustaining work");
        plan.bodylock_target_motion_valid = true;
        plan.bodylock_target_motion_px_per_sec = {60.f, 0.f};
        config.range_position_response = false;
        require_true(near(BodylockFollowController(config).compute(plan).x, .004416f, 1e-6f),
            "legacy noncanonical motion policy is outside this change");
        ResponseModelAimRequest request;
        request.range_position_response = request.delay_aware_velocity_response = true;
        request.position_range_px = 150.f;
        request.response_px_per_stick_second = 1000.f;
        request.response_curve.algorithm = AimResponseCurveAlgorithm::Linear;
        request.minimum_position_stick = 0.f;
        request.error_px = {4.f, 0.f};
        request.arrival_radius_px = 4.f;
        const float boundary_speed = solve_response_model_aim(request).position_stick.x;
        request.arrival_radius_px = 16.f;
        const float inner_speed = solve_response_model_aim(request).position_stick.x;
        require_true(inner_speed > 0.f && inner_speed < boundary_speed,
            "zero pursuit must retain a continuous correction shaped by the follow radius");
        request.error_px = {-4.f, 0.f};
        require_true(near(solve_response_model_aim(request).position_stick.x, -inner_speed, 1e-6f),
            "a real reversal must change position correction direction immediately");
        request.taper_pending_camera_travel = true;
        require_true(near(solve_response_model_aim(request).position_stick.x, -inner_speed, 1e-6f),
            "without outstanding camera travel the near-point taper must be identical");
        request.position_stopping_reserve_px = {20.f, 0.f};
        require_true(near(solve_response_model_aim(request).position_stick.x, -boundary_speed, 1e-6f),
            "drifting out of the follow range must keep the measured correction on the new target");
        request.error_px = {};
        require_true(solve_response_model_aim(request).position_stick.x == 0.f,
            "outstanding manual motion alone cannot request a counter-command at center");
        request.taper_pending_camera_travel = false;
        request.position_stopping_reserve_px = {};
        request.arrival_radius_px = 2.f;
        request.authority = .0736f;
        request.error_px = {.1f, -.2f};
        request.minimum_position_stick = .5f;
        request.motion_is_sustaining_target_motion = true;
        const auto stationary = solve_response_model_aim(request);
        request.relative_velocity_px_per_sec = {20.f, -10.f};
        const auto moving = solve_response_model_aim(request);
        require_true(near(moving.position_stick.x, stationary.position_stick.x, 1e-7f) &&
            near(moving.position_stick.y, stationary.position_stick.y, 1e-7f) &&
            near(stationary.pre_curve_stick.x, stationary.position_stick.x*request.authority, 1e-7f) &&
            near(moving.pre_curve_stick.x-stationary.pre_curve_stick.x, .02f, 1e-7f),
            "position pursuit gain stays unchanged while valid sustaining velocity retains physical units");
        request.max_force.x = 0.f;
        const auto disabled = solve_response_model_aim(request);
        require_true(disabled.stick.x == 0.f && disabled.stick.y > 0.f,
            "sustaining motion cannot reactivate a disabled axis");
        request.motion_is_error_rate_lookahead = true;
        request.max_force.x = 1.f;
        const auto lookahead = solve_response_model_aim(request);
        require_true(near(lookahead.pre_curve_stick.x,
            (lookahead.position_stick.x+lookahead.bounded_motion_stick.x)*request.authority, 1e-7f),
            "error rate lookahead cannot claim total target motion ownership");
    });
    registry.add_case("BaseBodyLock", "velocity_feedback_delay_curve_and_geometry_ownership", [] {
        using namespace controller_native;
        for (auto curve : {AimResponseCurveAlgorithm::Linear, AimResponseCurveAlgorithm::CodDynamicLegacyLut}) {
            BodylockFollowControllerConfig config;
            config.range_position_response = true;
            config.response_time_x_seconds = config.response_time_y_seconds = .005f;
            config.response_curve.algorithm = curve;
            config.max_force_x = config.max_force_y = .8f;
            BodylockFollowController controller(config);
            auto plan = active_plan(1, 0);
            plan.response_scale = 1600;
            plan.position_arrival_radius_px = 2;
            const auto fresh = controller.compute(plan);
            plan.source_capture_age_ms = 40;
            const auto delayed = controller.compute(plan);
            const auto speed = forward_aim_response_curve(delayed, config.response_curve);
            const float budget_seconds = 2.f * (.040f + config.response_effect_delay_seconds);
            require_true(speed.x * plan.response_scale <= 1.f / budget_seconds + .001f,
                "the nonlinear inverse cannot bypass the delayed camera-velocity budget");
            require_true(delayed.x > 0 && delayed.x < fresh.x,
                "older feedback lowers correction gain without adding an output wait");
            plan.position_response_radius_px = 300;
            require_true(near(controller.compute(plan).x, delayed.x),
                "search geometry is not a hidden BodyLock velocity gain");
            plan.error_px = {};
            plan.bodylock_target_motion_valid = true;
            plan.bodylock_target_motion_px_per_sec = {90, 0};
            const auto following = forward_aim_response_curve(controller.compute(plan), config.response_curve);
            require_true(near(following.x * plan.response_scale, 90, .002f),
                "feedback damping does not slow confirmed centered target motion");
            plan.bodylock_target_motion_valid = false;
            plan.error_rate_px_per_sec = {500, 500};
            const auto unconfirmed = controller.compute(plan);
            require_true(unconfirmed.x == 0 && unconfirmed.y == 0,
                "unconfirmed screen rate cannot create centered motion authority");
            plan.error_px = {.3f, 0};
            plan.error_rate_px_per_sec = {-100, 0};
            require_true(controller.compute(plan).x >= 0,
                "unconfirmed motion must not reverse the delay-limited position correction");
        }
    });
    registry.add_context_case("BaseBodyLock", "delayed_stationary_target_converges_without_limit_cycle", stationary_approach_directions);
    registry.add_case("BaseBodyLock","continuous_point_braking_without_floor_override", [] {
        using namespace controller_native;
        for (float radius : {2.f,12.f}) {
            ResponseModelAimRequest r;
            r.range_position_response=true;r.position_range_px=150;
            r.minimum_position_stick=.3f;r.arrival_radius_px=radius;
            r.response_px_per_stick_second=1600;r.arrival_horizon_seconds=.04f;
            r.error_px={radius-.001f,0};const auto a=solve_response_model_aim(r).stick;
            r.error_px={radius+.001f,0};const auto b=solve_response_model_aim(r).stick;
            require_true(std::abs(b.x-a.x)<.001f,"point radius cannot introduce a force step");
            r.error_px={.01f,0};
            require_true(solve_response_model_aim(r).stick.x<.001f,"pursuit floor must yield at the actual point");
            r.error_px={0,0};r.relative_velocity_px_per_sec={90,0};r.motion_is_sustaining_target_motion=true;
            require_true(near(solve_response_model_aim(r).stick.x,90.f/1600),"centered moving target retains sustaining speed");
        }
    });
    registry.add_case("BaseBodyLock","range_envelope_survives_curves_and_preserves_motion", [] {
        using namespace controller_native;
        ResponseModelAimRequest request;
        request.range_position_response=true;request.position_range_px=150;
        request.arrival_horizon_seconds=.005f;request.max_force={.8f,.6f};
        for(auto curve : {AimResponseCurveAlgorithm::Linear,AimResponseCurveAlgorithm::CodDynamicLegacyLut,AimResponseCurveAlgorithm::CustomLut}) {
            request.response_curve.algorithm=curve;
            request.response_curve.custom_count=3;
            request.response_curve.custom_stick={0,.5f,1};request.response_curve.custom_response={0,.02f,1};
            float previous=0;
            for(float ratio : {0.f,.0001f,.001f,.01f,.05f,.1f,.25f,.5f,1.f}) {
                request.error_px={150*ratio,0};
                const auto output=solve_response_model_aim(request);
                const float response = curve_forward_magnitude(output.stick.x, request.response_curve);
                require_true(response<=.8f*std::sqrt(ratio)+1e-6f && response>=previous-1e-6f,
                    "fast timing and nonlinear curves cannot bypass distance envelope or reverse monotonicity");
                previous=response;
            }
            request.error_px={0,0};request.relative_velocity_px_per_sec={100,0};
            request.motion_is_sustaining_target_motion=true;
            const auto moving=solve_response_model_aim(request);
            require_true(moving.stick.x>0,"confirmed moving target still needs motion at the center");
            request.motion_is_sustaining_target_motion=false;
            require_true(solve_response_model_aim(request).stick.x==0,"unconfirmed rate cannot own centered force");
            request.relative_velocity_px_per_sec={};
        }
        request.response_curve.algorithm=AimResponseCurveAlgorithm::Linear;
        request.minimum_position_stick=.15f;request.arrival_radius_px=2;request.arrival_horizon_seconds=1;
        for(float error : {30.f,10.f,3.f,2.01f}) {
            request.error_px={error,0};
            require_true(solve_response_model_aim(request).stick.x>0,"continue toward the point with a bounded final approach");
        }
        for(float error : {2.f,1.f,0.f,-1.f,-2.f}) {
            request.error_px={error,0};
            const float actual=solve_response_model_aim(request).stick.x;
            require_true(error==0 ? actual==0 : actual*error>0,"point neighborhood tapers continuously toward the actual point");
        }
        request.error_px={3,0};request.relative_velocity_px_per_sec={-100,0};
        request.motion_is_error_rate_lookahead=true;
        require_true(solve_response_model_aim(request).stick.x==0,
            "pursuit floor must not override a complete stopping lookahead");
        request.minimum_position_stick=0;
        require_true(solve_response_model_aim(request).stick.x==0,
            "zero low-speed reference must preserve full lookahead cancellation");
        request.minimum_position_stick=.15f;
        request.error_px={2,0};
        require_true(solve_response_model_aim(request).stick.x==0,
            "lookahead must stop at the point radius");
        request.motion_is_error_rate_lookahead=false;
        request.motion_is_sustaining_target_motion=true;request.relative_velocity_px_per_sec={100,0};
        require_true(solve_response_model_aim(request).stick.x>0,
            "point arrival retains verified moving target feedforward");
        request.motion_is_sustaining_target_motion=false;request.relative_velocity_px_per_sec={};
        request.minimum_position_stick=0;request.arrival_radius_px=0;request.arrival_horizon_seconds=.005f;
        request.response_curve.algorithm=AimResponseCurveAlgorithm::Linear;request.error_px={15,0};
        request.position_range_px=150;const float near=solve_response_model_aim(request).stick.x;
        request.position_range_px=300;const float wider=solve_response_model_aim(request).stick.x;
        require_true(std::abs(wider/near-std::sqrt(.5f))<1e-5f,"real range changes must reach the solver");
    });
    registry.add_case("BaseBodyLock","bounded_position_and_disabled_axis_boundaries", [] {
        controller_native::ResponseModelAimRequest request;
        request.response_curve.algorithm=controller_native::AimResponseCurveAlgorithm::Linear;
        request.range_position_response=true;request.position_range_px=150.f;request.arrival_horizon_seconds=.08f;
        request.max_force={.8f,.8f};request.error_px={32,0};
        const auto output=controller_native::solve_response_model_aim(request);
        require_true(near(output.stick.x,.8f*std::sqrt(32.f/150.f)),"32 px / 80 ms must not hit the 80 percent cap");
        request.error_px={150,0};
        require_true(near(controller_native::solve_response_model_aim(request).stick.x,.8f),"far position retains full configured force");
        request.max_force={0,.8f};request.error_px={10000,1};
        const auto disabled=controller_native::solve_response_model_aim(request);
        require_true(disabled.stick.x==0 && near(disabled.stick.y,-.025f),
            "disabled horizontal axis must not attenuate the vertical position response");
        controller_native::AdsAcquisitionControllerConfig ads;
        ads.range_position_response=true;ads.arrival_horizon_seconds=.08f;ads.force_headroom=1;
        ads.response_curve.algorithm=controller_native::AimResponseCurveAlgorithm::Linear;
        auto plan=active_plan(10,-5);plan.mode=pipeline_contract::ControlMode::AdsAcquire;
        plan.normalized_size=.01f;
        const auto small=controller_native::AdsAcquisitionController(ads).compute(plan);
        plan.normalized_size=.9f;
        const auto large=controller_native::AdsAcquisitionController(ads).compute(plan);
        require_true(near(small.x,large.x) && near(small.y,large.y),"explicit ADS time cannot shrink with size");
        plan.error_px.y=5;
        const auto below=controller_native::AdsAcquisitionController(ads).compute(plan);
        require_true(near(small.y,-below.y),"explicit ADS time is direction independent");
    });
    registry.add_context_case("BaseBodyLock","range_response_delayed_plant_sweep", [](const native_test::TestContext& context) {
        // This fixture advances the simulated camera one millisecond per tick.
        constexpr int hold_ms = 40;
        constexpr int tail_ms = 250;
        // dev 5f745663: largest settled tail over both seeds was 0.273623 px.
        constexpr double excess_limit_px = .274 + 1.;
        std::ofstream report(context.artifact_path("range-response-plant.csv"));
        report << "seed,case,ticks,time_ms,cap,delay_ms,noise_px,initial_px,final_px,peak_overshoot_px,first_within_8_ms,radius_px,minimum_stick,first_within_2_ms,settled_within_2_ms,tail_excess_250ms_px\n";
        for(unsigned seed : {100621u,915731u}) {
            std::mt19937 rng(seed);std::uniform_real_distribution<float> unit(0,1);
            for(int scenario=0;scenario<80;++scenario) {
                const int ticks=scenario%2 ? 12000 : 2000;
                const int delay=(scenario%4)*10;
                const float time=.02f+unit(rng)*.33f,cap=.2f+unit(rng)*.8f,noise=unit(rng)*.4f;
                float error=20+unit(rng)*180,overshoot=0;const float initial=error;
                std::vector<float> history(delay+1,0);int arrival=-1,point_arrival=-1;
                int last_outside = -1;
                double tail_travel = 0, tail_displacement = 0;
                controller_native::ResponseModelAimRequest request;
                request.response_curve.algorithm=controller_native::AimResponseCurveAlgorithm::Linear;
                request.range_position_response=true;request.position_range_px=250.f;request.minimum_position_stick=.10f+.05f*(scenario%3);request.arrival_radius_px=2;request.arrival_horizon_seconds=time;request.max_force={cap,cap};
                for(int tick=0;tick<ticks;++tick) {
                    request.error_px={error+(unit(rng)*2-1)*noise,0};
                    const auto aim=controller_native::solve_response_model_aim(request).stick;
                    require_true(std::isfinite(aim.x) && std::abs(aim.x)<=cap+1e-6f,"random delayed plant obeys the force envelope");
                    require_true(aim.x*request.error_px.x>=0,
                        "continuous position approach cannot push away from the observed point");
                    const int slot=tick%history.size();const float delivered=history[slot];history[slot]=aim.x;
                    const float camera_step_px = delivered*500*.001f;
                    error-=camera_step_px;overshoot=std::max(overshoot,-error);
                    if (std::abs(error) > 2.f) last_outside = tick;
                    if (tick >= ticks - tail_ms) {
                        tail_travel += std::abs(camera_step_px);
                        tail_displacement += camera_step_px;
                    }
                    if(arrival<0 && std::abs(error)<=8)arrival=tick;
                    if(point_arrival<0 && std::abs(error)<=2)point_arrival=tick;
                }
                const int stable_start = last_outside + 1;
                const int settled = ticks - stable_start >= hold_ms ? stable_start : -1;
                const double excess = tail_travel - std::abs(tail_displacement);
                report << seed << ',' << scenario << ',' << ticks << ',' << time*1000 << ',' << cap << ',' << delay << ','
                    << noise << ',' << initial << ',' << error << ',' << overshoot << ',' << arrival << ',' << request.position_range_px << ',' << request.minimum_position_stick << ',' << point_arrival << ','
                    << settled << ',' << excess << '\n';
                if ((ticks > 2000 && settled < 0) ||
                    (settled >= 0 && settled <= ticks - tail_ms && excess > excess_limit_px)) {
                    throw std::runtime_error("stationary plant seed=" + std::to_string(seed) +
                        " case=" + std::to_string(scenario) + " first_within_2_ms=" +
                        std::to_string(point_arrival) + " settled_within_2_ms=" +
                        std::to_string(settled) + " tail_excess_250ms_px=" + std::to_string(excess) +
                        " (settled tail limit " + std::to_string(excess_limit_px) + " px)");
                }
            }
        }
    });

    registry.add_context_case("BaseBodyLock", "independent_limits_and_response_randomized", [](const native_test::TestContext& context) {
        std::ofstream report(context.artifact_path("independent-assist-parameters.csv"));
        require_true(report.good(),"parameter scenario report must open");
        report << "seed,scenario,ticks,cap_x,cap_y,time_x_ms,time_y_ms,max_follow_ellipse,max_ads_ellipse\n";
        // Independent development/validation seeds; short and long streams.
        for (unsigned seed : {61006u, 817193u}) {
            std::mt19937 random(seed);
            std::uniform_real_distribution<float> unit(0.f,1.f);
            for (int scenario=0;scenario<80;++scenario) {
                controller_native::BodylockFollowControllerConfig config;
                config.range_position_response=true;
                config.minimum_position_stick=0;
                config.response_curve.algorithm=scenario%2 ? controller_native::AimResponseCurveAlgorithm::Linear : controller_native::AimResponseCurveAlgorithm::CodDynamicLegacyLut;
                config.max_force_x=.02f+.98f*unit(random);
                config.max_force_y=.02f+.98f*unit(random);
                config.response_time_x_seconds=.005f+.995f*unit(random);
                config.response_time_y_seconds=.005f+.995f*unit(random);
                controller_native::BodylockFollowController controller(config);
                controller_native::AdsAcquisitionControllerConfig ads_config;
                ads_config.force_headroom=1.f;
                ads_config.range_position_response=true;
                ads_config.minimum_position_stick=0;
                ads_config.response_curve=config.response_curve;
                ads_config.max_force_x=config.max_force_x;
                ads_config.max_force_y=config.max_force_y;
                ads_config.arrival_horizon_seconds=.06f+.29f*unit(random);
                controller_native::AdsAcquisitionController ads(ads_config);
                const int ticks=scenario%2 ? 2400 : 128;
                float follow_peak=0,ads_peak=0;
                for (int tick=0;tick<ticks;++tick) {
                    auto plan=active_plan((unit(random)-.5f)*640,(unit(random)-.5f)*512);
                    plan.position_response_radius_px=1.f+1999.f*unit(random);
                    plan.aim_authority=unit(random);
                    plan.reliability=unit(random);
                    plan.normalized_size=unit(random);
                    plan.response_scale=80.f+3920.f*unit(random);
                    plan.error_rate_px_per_sec={(unit(random)-.5f)*1000,(unit(random)-.5f)*1000};
                    if (tick%29==0) plan.lifecycle=pipeline_contract::TargetLifecycle::None;
                    const auto result=controller.compute_detailed(plan);
                    const auto delivered=controller_native::forward_aim_response_curve(result.stick, config.response_curve);
                    follow_peak=std::max(follow_peak,std::hypot(delivered.x/config.max_force_x,delivered.y/config.max_force_y));
                    require_true(std::isfinite(result.stick.x) && std::isfinite(result.stick.y) &&
                        std::abs(delivered.x)<=config.max_force_x+1e-6f &&
                        std::abs(delivered.y)<=config.max_force_y+1e-6f,"follow must honor independent normalized limits");
                    if(plan.lifecycle!=pipeline_contract::TargetLifecycle::None) {
                        require_true(near(result.response_horizon_seconds,config.response_time_x_seconds) &&
                            near(result.response_horizon_y_seconds,config.response_time_y_seconds),"time is independent of limit, error, reliability and plant response");
                    } else require_true(result.stick.x==0 && result.stick.y==0,"inactive follow must remain neutral");
                    const float fraction=std::sqrt(std::min(1.f,std::hypot(plan.error_px.x,plan.error_px.y)/plan.position_response_radius_px));
                    require_true(std::hypot(delivered.x/config.max_force_x,delivered.y/config.max_force_y)<=1.f+1e-5f,
                        "velocity feedback stays inside the configured joint actuator budget");
                    plan.mode=pipeline_contract::ControlMode::AdsAcquire;
                    const auto acquisition=controller_native::forward_aim_response_curve(ads.compute(plan), config.response_curve);
                    require_true(std::hypot(acquisition.x/config.max_force_x,acquisition.y/config.max_force_y)<=fraction+1e-5f,
                        "ADS demand stays inside the geometry budget after the response curve");
                    ads_peak=std::max(ads_peak,std::hypot(acquisition.x/config.max_force_x,acquisition.y/config.max_force_y));
                    require_true(std::abs(acquisition.x)<=config.max_force_x+1e-6f &&
                        std::abs(acquisition.y)<=config.max_force_y+1e-6f,"ADS must not multiply explicit limits by hidden headroom");
                }
                require_true(follow_peak<=1.00001f && ads_peak<=1.00001f,"both stages retain joint ellipse bounds");
                report << seed << ',' << scenario << ',' << ticks << ',' << config.max_force_x << ',' << config.max_force_y << ','
                    << config.response_time_x_seconds*1000 << ',' << config.response_time_y_seconds*1000 << ',' << follow_peak << ',' << ads_peak << '\n';
                const auto before=controller.compute_detailed(active_plan(.01f,.01f));
                controller.set_force_limits(1.f,1.f);
                const auto after=controller.compute_detailed(active_plan(.01f,.01f));
                require_true(near(before.position_stick.x,after.position_stick.x) &&
                    near(before.position_stick.y,after.position_stick.y),"changing a cap must not change unsaturated position demand");
            }
        }
    });
    registry.add_context_case("BaseBodyLock", "center_crossing_incident", test_center_crossing_incident);
    registry.add_case("BaseBodyLock", "inactive_plan_is_neutral", test_inactive_plan_is_neutral);
    registry.add_case("BaseBodyLock", "current_error_owns_position_proposal", test_current_error_owns_position_proposal);
    registry.add_case("BaseBodyLock", "cue_uses_same_source_owned_solve", test_cue_lifecycle_uses_same_source_owned_solve);
    registry.add_case("BaseBodyLock", "motion_cannot_reverse_position_axis", test_motion_cannot_reverse_current_position_axis);
    registry.add_case("BaseBodyLock", "orthogonal_motion_cannot_mask_reversal", test_orthogonal_motion_cannot_mask_bodylock_axis_reversal);
    registry.add_case("BaseBodyLock", "force_envelope_remains_bounded", test_force_envelope_remains_bounded);
    registry.add_case("BaseBodyLock", "aligned_motion_replaces_screen_hint", test_aligned_target_motion_replaces_screen_relative_hint);
}
