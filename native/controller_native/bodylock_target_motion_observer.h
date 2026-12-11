#pragma once

#include "pipeline_contract/target_plan.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace controller_native {

struct BodylockTargetMotionObserverConfig {
    float minimum_interval_seconds = 0.004f;
    float maximum_interval_seconds = 0.040f;
    float minimum_response_px_per_stick_second = 50.0f;
    float maximum_response_px_per_stick_second = std::numeric_limits<float>::max();
    float maximum_target_motion_stick = 1.25f;
    // Integrate a short capture history before differentiating. Continuous
    // slew limits bound the remaining noise without a start threshold.
    float rise_slew_stick_per_second = 8.0f;
    float decay_slew_stick_per_second = 20.0f;
    float maximum_hold_seconds = 0.055f;
    std::uint32_t minimum_samples = 2;
};

struct BodylockTargetMotionObservation {
    std::uint64_t target_id = 0;
    double capture_seconds = 0.0;
    float interval_seconds = 0.0f;
    pipeline_contract::Vec2f observed_screen_rate_px_per_sec{};
    // Normalized tracking camera-response command, excluding the independent
    // recoil feed-forward contribution before curve mapping. Including recoil
    // would recursively train the compensator into sustaining target motion.
    pipeline_contract::Vec2f average_delivered_stick{};
    float response_px_per_stick_second = 500.0f;
    float reliability = 0.0f;
    bool direct_person_observation = false;
    bool current_cue_observation = false;
    // Observed person height is the projective scale, independent of pose width.
    // Zero keeps the legacy producer's unscaled motion policy.
    float target_height_px = 0.0f;
    // Rendered camera work can straddle adjacent captures during ADS.
    bool account_for_frame_phase = false;
    bool scene_motion_x_valid = false;
    float scene_relative_x_px_per_sec = 0.f;
    float response_y_px_per_stick_second = 0.f;
};

struct BodylockTargetMotionEstimate {
    float response_px_per_stick_second = 500.f;
    float response_y_px_per_stick_second = 500.f;
    // Total camera command that would make the selected target stationary on
    // screen. This is target motion, not residual screen motion and not an AI
    // delta to add to the user's stick.
    pipeline_contract::Vec2f target_motion_stick{};
    pipeline_contract::Vec2f aligned_delivered_stick{};
    float confidence = 0.0f;
    std::uint32_t accepted_samples = 0;
    bool valid = false;
    bool current_cue_observation = false;
};

class BodylockTargetMotionObserver {
public:
    explicit BodylockTargetMotionObserver(
        BodylockTargetMotionObserverConfig config = {}) noexcept;

    bool update(const BodylockTargetMotionObservation& observation) noexcept;
    BodylockTargetMotionEstimate estimate(
        std::uint64_t target_id,
        double now_seconds) const noexcept;
    void begin_target(std::uint64_t target_id) noexcept;
    void reset() noexcept;

private:
    // Cover the full 25 ms integration horizon even at the accepted 4 ms
    // minimum interval, including the partially used oldest interval. Five
    // slots silently shortened smoothing when fresh motion updates exceeded
    // 200 Hz, amplifying noise precisely when observation cadence improved.
    static constexpr std::size_t kHistoryWindow = 8;

    pipeline_contract::Vec2f robust_measurement(float& phase_scale_x) const noexcept;
    float slew_axis(float current, float target, float dt_seconds,
                    float rise_per_second) const noexcept;

    BodylockTargetMotionObserverConfig config_{};
    struct MotionSample {
        pipeline_contract::Vec2f measured{};
        float phase_adjustment_x = 0.f;
    };
    std::array<MotionSample, kHistoryWindow> measurements_{};
    std::array<float, kHistoryWindow> intervals_{};
    std::size_t measurement_count_ = 0;
    std::size_t measurement_write_index_ = 0;
    pipeline_contract::Vec2f filtered_motion_stick_{};
    float published_motion_x_ = 0.f;
    pipeline_contract::Vec2f last_aligned_delivered_stick_{};
    std::uint64_t target_id_ = 0;
    double last_capture_seconds_ = 0.0;
    float confidence_ = 0.0f;
    float response_scale_ = 500.f;
    float response_scale_y_ = 500.f;
    std::uint32_t accepted_samples_ = 0;
    bool initialized_ = false;
    bool last_observation_was_cue_ = false;
};

}  // namespace controller_native
