#include "response_model_aim_solver.h"

#include <algorithm>
#include <cmath>

namespace controller_native {
namespace {

float smoothstep(float value) noexcept {
    const float x = std::clamp(value, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

}  // namespace

ResponseModelAimOutput solve_response_model_aim(
    const ResponseModelAimRequest& request) noexcept {
    ResponseModelAimOutput output;
    // Canonical gamepad strength is a percentage of the selected curve's
    // normalized response. Legacy/mouse solvers retain their stick budgets.
    const bool response_budget = request.range_position_response;
    const auto to_budget = [&](pipeline_contract::Vec2f calibrated,
                               const AimResponseCurveConfig& curve) noexcept {
        return response_budget ? calibrated
            : inverse_aim_response_curve(calibrated, curve);
    };
    const auto from_budget = [&](pipeline_contract::Vec2f value,
                                 const AimResponseCurveConfig& curve) noexcept {
        return response_budget ? value
            : forward_aim_response_curve(value, curve);
    };
    const float response = std::max(
        1.0f, std::fabs(request.response_px_per_stick_second));
    const float response_y = request.response_y_px_per_stick_second >= 1.f
        ? request.response_y_px_per_stick_second : response;
    const float horizon = std::clamp(
        request.arrival_horizon_seconds, kArrivalHorizonMinimumSeconds, kArrivalHorizonMaximumSeconds);
    const float horizon_y = std::clamp(
        request.arrival_horizon_y_seconds > 0.0f
            ? request.arrival_horizon_y_seconds
            : request.arrival_horizon_seconds,
        kArrivalHorizonMinimumSeconds, kArrivalHorizonMaximumSeconds);
    const float authority = std::clamp(request.authority, 0.0f, 1.0f);
    const float motion_weight = std::clamp(request.motion_weight, 0.0f, 2.0f);
    const bool point_policy = request.point_tolerance_px > 0.0f;
    const auto point_error = [&](float error) noexcept {
        return point_policy && std::fabs(error) <= request.point_tolerance_px
            ? 0.0f : error;
    };
    const auto remaining_error = [](float error,float reserve) noexcept {
        // Already delivered work may brake to zero, not reverse an axis
        // before the source position itself crosses the point.
        return error*reserve>0.f ? std::copysign(std::max(0.f,std::fabs(error)-std::fabs(reserve)),error) : error;
    };
    pipeline_contract::Vec2f control_error{
        point_error(remaining_error(request.error_px.x,request.position_stopping_reserve_px.x)),
        -point_error(remaining_error(request.error_px.y,request.position_stopping_reserve_px.y))};
    if (request.range_position_response) {
        if (request.max_force.x <= 0.f) control_error.x = 0.f;
        if (request.max_force.y <= 0.f) control_error.y = 0.f;
    }
    const pipeline_contract::Vec2f control_velocity{
        request.range_position_response && request.max_force.x <= 0.f ? 0.f : request.relative_velocity_px_per_sec.x,
        request.range_position_response && request.max_force.y <= 0.f ? 0.f : -request.relative_velocity_px_per_sec.y};
    output.position_stick = {
        control_error.x / (horizon * response),
        control_error.y / (horizon_y * response_y),
    };
    output.motion_stick = {
        control_velocity.x / response * motion_weight,
        control_velocity.y / response_y * motion_weight,
    };
    output.bounded_motion_stick = output.motion_stick;
    const auto bound_opposing_axis = [&request](float position, float motion,
                                         bool& bound_applied) noexcept {
        constexpr float kNearCenterPositionStick = 0.12f;
        if (request.point_tolerance_px > 0.0f) {
            // A point tolerance is not a person-box acceptance test. Inside
            // it, neither noisy velocity nor exact-zero feed-forward may
            // restart the axis. Outside it, keep at least half the position
            // correction; preserve the stronger legacy position guarantee
            // farther from center. Motion may help, but cannot dominate D.
            const float magnitude = std::fabs(position);
            const float retention = std::max(0.5f,
                smoothstep(magnitude / kNearCenterPositionStick));
            const float limit = position * motion < 0.0f
                ? magnitude * (1.0f - retention) : magnitude;
            const float bounded = std::clamp(motion, -limit, limit);
            bound_applied = bound_applied || std::fabs(bounded - motion) > 1e-6f;
            return bounded;
        }
        if (request.motion_is_sustaining_target_motion &&
            !request.motion_is_error_rate_lookahead) {
            // Sustaining motion remains necessary on BOTH sides of zero.
            // Blend an opposing estimate out over the existing position
            // neighborhood; a sign change alone must not release a full
            // feed-forward command. Beyond that neighborhood position owns
            // the axis again. This is spatial arbitration, not a time filter.
            const float bounded = position * motion < 0.0f
                ? motion * (1.0f - smoothstep(
                    std::fabs(position) / kNearCenterPositionStick))
                : motion;
            bound_applied = bound_applied || std::fabs(bounded - motion) > 1e-6f;
            return bounded;
        }
        if (position * motion >= 0.0f) {
            // Use the same position-owned neighborhood on both sides of zero.
            // The former opposing-only envelope tended to zero on approach,
            // then released the entire lookahead at zero/after crossing.
            // The same boundary applies to unconfirmed BodyLock screen rate:
            // camera/geometry noise cannot establish sustaining target motion.
            const float bounded = motion * smoothstep(
                std::fabs(position) / kNearCenterPositionStick);
            bound_applied = bound_applied || std::fabs(bounded - motion) > 1e-6f;
            return bounded;
        }
        // ADS motion is a stopping lookahead of this source error, so retain
        // its full braking contribution up to cancellation of position. The
        // BodyLock feed-forward envelope erased this brake outside the small
        // center neighborhood, leaving an approaching target driven as hard
        // as a stationary one. Neither policy may predict through position
        // and reverse the requested axis. Capture-aligned sustaining motion
        // has already taken its separately qualified branch above.
        const float center_envelope = smoothstep(
            std::fabs(position) / kNearCenterPositionStick);
        const float maximum_opposing_motion = std::fabs(position) *
            (request.motion_is_error_rate_lookahead ? 1.0f : 1.0f - center_envelope);
        const float bounded_magnitude = std::min(
            std::fabs(motion), maximum_opposing_motion);
        if (bounded_magnitude + 1.0e-6f < std::fabs(motion)) {
            bound_applied = true;
        }
        return std::copysign(bounded_magnitude, motion);
    };

    bool feedback_limited = false;
    if (request.range_position_response && request.delay_aware_velocity_response) {
        if (!std::isfinite(request.position_range_px) || request.position_range_px <= 0.f)
            return {};
        float feedback_time = std::max(kVelocityFeedbackMinimumSeconds,
            kVelocityFeedbackDelayMargin * std::max(0.f, request.feedback_delay_seconds));
        const float distance = std::hypot(control_error.x, control_error.y);
        // During follow, bound speed by the measured error over the full
        // feedback horizon and by the residual over at least one delay.
        // Applying the full margin to the residual double-counts camera
        // travel. Project onto the residual so stopped/disabled axes cannot
        // increase the budget. Screen Y and control Y have opposite signs.
        // A transfer already spends its own countdown and uses both ends of
        // pending travel for taper. Keep its original braking margin.
        if (!request.taper_pending_camera_travel) {
            const float projected = request.error_px.x * control_error.x -
                request.error_px.y * control_error.y;
            const float residual_squared = control_error.x * control_error.x +
                control_error.y * control_error.y;
            if (projected > residual_squared) {
                feedback_time *= std::max(1.f / kVelocityFeedbackDelayMargin,
                    residual_squared / projected);
            }
        }
        const float hx = std::max(horizon, feedback_time);
        const float hy = std::max(horizon_y, feedback_time);
        pipeline_contract::Vec2f velocity{control_error.x / hx, control_error.y / hy};
        const float nominal_speed = std::hypot(velocity.x, velocity.y);
        // Work in calibrated camera-velocity coordinates. A minimum stick
        // reference becomes a smooth pursuit preference, not a positive lower
        // bound that repeatedly drives through a delayed stationary point.
        const float directional_response = response == response_y || velocity.y == 0.f ? response
            : nominal_speed / std::hypot(velocity.x / response, velocity.y / response_y);
        const float reference_speed = directional_response * from_budget(
            {std::max(0.f, request.minimum_position_stick), 0.f}, request.response_curve).x;
        const float approach_distance = std::hypot(reference_speed * feedback_time,
            std::max(0.f, request.arrival_radius_px));
        const float pursuit_speed = reference_speed > 0.f
            ? reference_speed * std::tanh(distance / approach_distance) : 0.f;
        // Taper nominal position feedback inside the arrival radius even when
        // pursuit assistance is zero. Join the outer response with unit gain
        // and zero gain slope at the boundary. Sustaining motion stays separate.
        const float radius = request.arrival_radius_px;
        float taper_distance = distance;
        if (request.taper_pending_camera_travel && distance < radius) {
            const float x = request.max_force.x > 0.f ? request.error_px.x : 0.f;
            const float y = request.max_force.y > 0.f ? request.error_px.y : 0.f;
            const float pending_x = request.max_force.x > 0.f ? request.position_stopping_reserve_px.x : 0.f;
            const float pending_y = request.max_force.y > 0.f ? request.position_stopping_reserve_px.y : 0.f;
            taper_distance = std::max(std::hypot(x, y), std::hypot(x - pending_x, y - pending_y));
        }
        const float remaining = radius > taper_distance ? 1.f - taper_distance / radius : 0.f;
        const float requested_speed = std::max(nominal_speed * (1.f - remaining * remaining), pursuit_speed);
        const float speed = std::min(requested_speed, distance / feedback_time);
        if (nominal_speed > 0.f) {
            velocity.x *= speed / nominal_speed;
            velocity.y *= speed / nominal_speed;
        }
        output.position_stick = {velocity.x / response, velocity.y / response_y};
        feedback_limited = requested_speed > speed || hx > horizon || hy > horizon_y;
    }
    // Arbitrate motion against the correction that will actually be sent,
    // including its delay limit; nominal gain must not grant extra motion.
    bool position_motion_bound_applied = false;
    output.bounded_motion_stick = {
        bound_opposing_axis(output.position_stick.x, output.motion_stick.x,
                            position_motion_bound_applied),
        bound_opposing_axis(output.position_stick.y, output.motion_stick.y,
                            position_motion_bound_applied),
    };
    if (position_motion_bound_applied) {
        // Keep the existing public reason for telemetry/schema compatibility;
        // the constraint is now evaluated independently on each axis.
        output.radial_motion_bound_applied = true;
        output.radial_motion_bound_reason =
            ResponseModelConstraintReason::PositionRadialMotionBound;
    }
    // A canonical BodyLock estimate is already the total target velocity
    // needed to hold zero error. Identity authority limits its delivered
    // budget below; multiplying that velocity again here breaks feasible
    // centered tracking. Position keeps its existing gain. Screen-rate
    // lookahead and the legacy/mouse policies retain their original meaning.
    const bool total_target_velocity = request.range_position_response &&
        request.delay_aware_velocity_response && !point_policy &&
        request.motion_is_sustaining_target_motion &&
        !request.motion_is_error_rate_lookahead;
    output.pre_curve_stick = total_target_velocity
        ? pipeline_contract::Vec2f{
            output.position_stick.x * authority + output.bounded_motion_stick.x,
            output.position_stick.y * authority + output.bounded_motion_stick.y}
        : pipeline_contract::Vec2f{
            (output.position_stick.x + output.bounded_motion_stick.x) * authority,
            (output.position_stick.y + output.bounded_motion_stick.y) * authority};
    output.unclamped_stick = to_budget(
        output.pre_curve_stick, request.response_curve);

    // Authority is also a delivered per-axis budget, not only a gain before
    // the nonlinear response curve. Intersect it with the mode envelope: clear
    // evidence keeps the existing BodyLock cap, while a large no-cue error
    // cannot inflate weak evidence back into a near-full virtual stick.
    const float physical_authority = authority * request.authority_budget_scale;
    const float authority_budget = response_budget
        ? curve_forward_magnitude(physical_authority, request.response_curve)
        : physical_authority;
    const float max_x = std::min(
        std::max(0.0f, request.max_force.x), authority_budget);
    const float max_y = std::min(
        std::max(0.0f, request.max_force.y), authority_budget);
    if (max_x <= 0.0f) output.unclamped_stick.x = 0.0f;
    if (max_y <= 0.0f) output.unclamped_stick.y = 0.0f;
    bool range_limited = feedback_limited;
    if (request.range_position_response && !request.delay_aware_velocity_response) {
        // A canonical active plan must carry its coordinator-owned range.
        // Missing geometry cannot manufacture an unrestricted correction.
        if (!std::isfinite(request.position_range_px) || request.position_range_px <= 0.0f)
            return {};
        const float distance = std::hypot(
            max_x > 0.0f ? control_error.x : 0.0f,
            max_y > 0.0f ? control_error.y : 0.0f);
        const float fraction = std::sqrt(std::clamp(distance / request.position_range_px, 0.0f, 1.0f));
        pipeline_contract::Vec2f sustaining{};
        if (request.motion_is_sustaining_target_motion && !request.motion_is_error_rate_lookahead) {
            // Only capture-aligned real target motion can own centered work.
            sustaining = to_budget({
                output.bounded_motion_stick.x * authority,
                output.bounded_motion_stick.y * authority}, request.response_curve);
        }
        if (max_x <= 0.0f) sustaining.x = 0.0f;
        if (max_y <= 0.0f) sustaining.y = 0.0f;
        // ADS lookahead is a brake on the position-owned pursuit reference.
        // Establish that reference BEFORE braking. Flooring the residual would
        // restore almost-cancelled work and rotate its budget onto the other
        // axis. BodyLock sustaining motion retains its separate ownership.
        const bool ads_lookahead = request.motion_is_error_rate_lookahead;
        const auto position_reference = to_budget({
            output.position_stick.x * authority,
            output.position_stick.y * authority}, request.response_curve);
        pipeline_contract::Vec2f correction = ads_lookahead
            ? position_reference
            : pipeline_contract::Vec2f{
                output.unclamped_stick.x - sustaining.x,
                output.unclamped_stick.y - sustaining.y};
        float magnitude = std::hypot(correction.x, correction.y);
        const float correction_length = std::hypot(
            max_x > 0.0f ? correction.x / max_x : 0.0f,
            max_y > 0.0f ? correction.y / max_y : 0.0f);
        const float directional_cap = correction_length > 0.0f ? magnitude / correction_length : 0.0f;
        const float minimum = std::min(directional_cap, request.minimum_position_stick);
        const float budget = std::max(directional_cap * fraction, minimum);
        // A pursuit floor is not a license to overrun the point. Bound the
        // remaining position work by a 25 ms stopping horizon (vision age,
        // actuator delay and ordinary output slew). Convert through the same
        // user curve; a nonlinear inverse must not bypass the camera budget.
        // The configured point radius now shapes a continuous final approach,
        // rather than switching position between zero and the pursuit floor.
        constexpr float stopping_seconds = .025f;
        const float taper = distance > 0.f
            ? distance / std::hypot(distance, request.arrival_radius_px) : 0.f;
        const auto braking = to_budget({
            control_error.x / (response * stopping_seconds),
            control_error.y / (response_y * stopping_seconds)}, request.response_curve);
        const float braking_budget = std::hypot(braking.x, braking.y) * taper;
        const float delivered = magnitude > 0.f
            ? std::min(std::clamp(magnitude, minimum, budget), braking_budget) : 0.f;
        const float scale = magnitude > 0.f ? delivered / magnitude : 1.f;
        range_limited = magnitude > std::min(budget, braking_budget);
        // Apply in the selected budget space, then perform the inverse curve
        // once at the final output boundary for canonical gamepad commands.
        output.unclamped_stick = {
            sustaining.x + correction.x * scale,
            sustaining.y + correction.y * scale};
        if (ads_lookahead) {
            // Only the pursuit floor may raise the original position gain.
            // Do not attenuate a saturated position request before applying
            // lookahead: that would brake distant acquisition prematurely.
            // Both axes share the unbraked gain, so cancelling one cannot
            // transfer its floor budget into the other. Curve calibration and
            // the final physical envelope remain joint two-dimensional solves.
            const auto reference = from_budget(
                output.unclamped_stick, request.response_curve);
            const float original_magnitude = std::hypot(
                output.position_stick.x, output.position_stick.y) * authority;
            const float pursuit_gain = original_magnitude > 0.f
                ? std::max(1.f, std::hypot(reference.x, reference.y) / original_magnitude) : 1.f;
            output.pre_curve_stick.x *= pursuit_gain;
            output.pre_curve_stick.y *= pursuit_gain;
            output.unclamped_stick = to_budget(
                output.pre_curve_stick, request.response_curve);
            // Lookahead may increase demand for a receding point, but it still
            // obeys the existing range/point upper envelope. This is only a
            // cap: it must never restore the pursuit floor after braking.
            const float final_magnitude = std::hypot(output.unclamped_stick.x, output.unclamped_stick.y);
            const float final_ellipse = std::hypot(
                max_x > 0.f ? output.unclamped_stick.x / max_x : 0.f,
                max_y > 0.f ? output.unclamped_stick.y / max_y : 0.f);
            const float final_cap = final_ellipse > 0.f ? final_magnitude / final_ellipse : 0.f;
            const float upper = std::min(braking_budget,
                std::max(final_cap * fraction, std::min(final_cap, request.minimum_position_stick)));
            if (final_magnitude > upper) {
                const float upper_scale = upper / final_magnitude;
                output.unclamped_stick.x *= upper_scale;
                output.unclamped_stick.y *= upper_scale;
                range_limited = true;
            }
        }
    }
    if (request.range_position_response && request.motion_is_error_rate_lookahead &&
        pipeline_contract::finite(request.sustaining_velocity_px_per_sec) &&
        (request.sustaining_velocity_px_per_sec.x != 0.f ||
         request.sustaining_velocity_px_per_sec.y != 0.f)) {
        // Brake only the position-closing work. A centered moving point still
        // needs camera motion; summing sticks would double-count the curve.
        auto velocity = from_budget(output.unclamped_stick, request.response_curve);
        if (max_x > 0.f) velocity.x += request.sustaining_velocity_px_per_sec.x / response;
        if (max_y > 0.f) velocity.y -= request.sustaining_velocity_px_per_sec.y / response_y;
        output.pre_curve_stick = velocity;
        output.unclamped_stick = to_budget(velocity, request.response_curve);
        if (max_x <= 0.f) output.unclamped_stick.x = 0.f;
        if (max_y <= 0.f) output.unclamped_stick.y = 0.f;
    }
    const float normalized_x = max_x > 0.0f
        ? output.unclamped_stick.x / max_x : 0.0f;
    const float normalized_y = max_y > 0.0f
        ? output.unclamped_stick.y / max_y : 0.0f;
    const float ellipse_length = std::hypot(normalized_x, normalized_y);
    const float vector_scale = ellipse_length > 1.0f
        ? 1.0f / ellipse_length : 1.0f;
    output.stick = {
        output.unclamped_stick.x * vector_scale,
        output.unclamped_stick.y * vector_scale,
    };
    if (response_budget) {
        output.stick = normalized_aim_response_curve(output.stick, request.response_curve, true);
        output.unclamped_stick = normalized_aim_response_curve(
            output.unclamped_stick, request.response_curve, true);
    }
    output.limited = range_limited || ellipse_length > 1.0f;
    return output;
}

}  // namespace controller_native
