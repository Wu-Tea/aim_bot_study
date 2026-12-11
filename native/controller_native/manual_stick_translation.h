#pragma once

#include "runtime_config.h"

namespace controller_native {

// A user-supplied stick curve shapes the manual proposal before arbitration.
// The physical sample remains available separately for intent and handover.
inline bool has_manual_stick_mapping(const GamepadRuntimeConfig& config) noexcept {
    return config.output_transfer.response_model == GameStickResponseModel::OutputLut &&
           !config.ai_aim.adapter_direct_mouse_manual;
}

// Legacy output compensation still encodes the final report and decodes its
// feedback. A manual-only mapping has already been applied at input.
inline const GameStickTransferConfig& final_stick_transfer(const GamepadRuntimeConfig& config) noexcept {
    static const GameStickTransferConfig passthrough{};
    return has_manual_stick_mapping(config) ? passthrough : config.output_transfer;
}

inline pipeline_contract::Vec2f translate_manual_stick(
    pipeline_contract::Vec2f stick, const GamepadRuntimeConfig& config) noexcept {
    if (has_manual_stick_mapping(config)) {
        return config.follow_response_curve ? transfer_game_stick(stick, config.output_transfer) : stick;
    }
    if (!config.follow_response_curve || config.ai_aim.adapter_direct_mouse_manual ||
        config.aim_response_curve.algorithm == AimResponseCurveAlgorithm::Linear)
        return stick;
    if (!std::isfinite(stick.x) || !std::isfinite(stick.y)) return {};
    const float radius = std::hypot(stick.x, stick.y);
    // Keep exact center and the square report's outer rim/corners, just as
    // the existing output transfer does. Inside the circle retain direction.
    if (radius == 0.0f || radius >= 1.0f) return stick;
    const float scale = curve_forward_magnitude(radius, config.aim_response_curve) / radius;
    return {stick.x * scale, stick.y * scale};
}

// Prepared output mapping C never replaces the independently selected AI
// response B. Only legacy input-shaping profiles assume a linear solver.
inline const AimResponseCurveConfig& controller_response_curve(
    const GamepadRuntimeConfig& config) noexcept {
    static const AimResponseCurveConfig linear{};
    return config.follow_response_curve && !config.ai_aim.adapter_direct_mouse_manual &&
        config.output_transfer.response_model != GameStickResponseModel::OutputLut
        ? linear : config.aim_response_curve;
}

} // namespace controller_native
