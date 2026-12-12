#include "bodylock_target_motion_observer.h"

#include <algorithm>
#include <cmath>

namespace controller_native {
BodylockTargetMotionObserver::BodylockTargetMotionObserver(
    BodylockTargetMotionObserverConfig config) noexcept
    : config_(config) {}

bool BodylockTargetMotionObserver::update(
    const BodylockTargetMotionObservation& observation) noexcept {
    const float response_y = observation.response_y_px_per_stick_second == 0.f
        ? observation.response_px_per_stick_second : observation.response_y_px_per_stick_second;
    if (!std::isfinite(response_y) || response_y < config_.minimum_response_px_per_stick_second ||
        response_y > config_.maximum_response_px_per_stick_second || observation.target_id == 0 ||
        (!observation.direct_person_observation && !observation.current_cue_observation) ||
        !std::isfinite(observation.capture_seconds) ||
        !std::isfinite(observation.interval_seconds) ||
        observation.interval_seconds < config_.minimum_interval_seconds ||
        observation.interval_seconds > config_.maximum_interval_seconds ||
        !pipeline_contract::finite(
            observation.observed_screen_rate_px_per_sec) ||
        !pipeline_contract::finite(observation.average_delivered_stick) ||
        !std::isfinite(observation.response_px_per_stick_second) ||
        observation.response_px_per_stick_second <
            config_.minimum_response_px_per_stick_second ||
        observation.response_px_per_stick_second >
            config_.maximum_response_px_per_stick_second ||
        !std::isfinite(observation.reliability)) {
        return false;
    }

    if (target_id_ != observation.target_id) {
        begin_target(observation.target_id);
    }
    if (last_capture_seconds_ > 0.0 &&
        observation.capture_seconds <= last_capture_seconds_) {
        return false;
    }

    const float response = observation.response_px_per_stick_second;
    // Carry physical target velocity across camera calibration / mode changes.
    // Stored normalized values cannot silently acquire a new px/s meaning.
    const float transport = response_scale_ / response;
    const float transport_y = response_scale_y_ / response_y;
    for (auto& sample : measurements_) {
        sample.measured.x *= transport;
        sample.measured.y *= transport_y;
        sample.phase_adjustment_x *= transport;
    }
    filtered_motion_stick_.x*=transport;filtered_motion_stick_.y*=transport_y;
    response_scale_y_=response_y;
    response_scale_=response;
    // Screen Y grows downward while positive XInput Y moves the camera up.
    // Removing the causally aligned camera work therefore uses opposite signs
    // on Y and X:
    //   target_x = screen_x + R * stick_x
    //   target_y = screen_y - R * stick_y
    pipeline_contract::Vec2f measured_motion_stick{
        observation.average_delivered_stick.x +
            observation.observed_screen_rate_px_per_sec.x / response,
        observation.average_delivered_stick.y -
            observation.observed_screen_rate_px_per_sec.y / response_y,
    };
    float phase_adjustment_x = 0.f;
    if (observation.account_for_frame_phase && measurement_count_ != 0 &&
        std::fabs(observation.capture_seconds - observation.interval_seconds -
                  last_capture_seconds_) < 1e-5) {
        // The game may still be rendering the previous camera command as a
        // same-direction turn slows. Only subtract drift that this difference
        // can explain. A real stick reversal starts a different camera turn.
        const auto after_deceleration = [](float measured, float previous, float current, float published) {
            // An opposing sample must be able to discharge already published
            // tracking immediately. The observer's ordinary slew owns reversal.
            if (measured * published < 0.f || previous * current < 0.f || measured * previous >= 0.f ||
                std::fabs(current) >= std::fabs(previous)) return measured;
            const float alternate = measured + previous - current;
            return std::clamp(0.f, std::min(measured, alternate), std::max(measured, alternate));
        };
        phase_adjustment_x = after_deceleration(measured_motion_stick.x,
            last_aligned_delivered_stick_.x * transport, observation.average_delivered_stick.x,
            published_motion_x_ * transport) - measured_motion_stick.x;
        measured_motion_stick.y = after_deceleration(measured_motion_stick.y,
            last_aligned_delivered_stick_.y * transport_y, observation.average_delivered_stick.y,
            filtered_motion_stick_.y);
    }
    // Keep raw displacement evidence until opposite increments have cancelled.
    // Saturating derivatives here creates direction bias at unequal cadence.
    // The scene displacement already includes camera movement in the observed interval.
    if (observation.scene_motion_x_valid && std::isfinite(observation.scene_relative_x_px_per_sec)) {
        measured_motion_stick.x = observation.scene_relative_x_px_per_sec / response;
        phase_adjustment_x = 0.f;
    }
    measurements_[measurement_write_index_] = {measured_motion_stick, phase_adjustment_x};
    intervals_[measurement_write_index_] = observation.interval_seconds;
    measurement_write_index_ =
        (measurement_write_index_ + 1) % measurements_.size();
    measurement_count_ = std::min(
        measurements_.size(), measurement_count_ + 1);
    ++accepted_samples_;
    last_capture_seconds_ = observation.capture_seconds;
    last_observation_was_cue_ = observation.current_cue_observation;
    last_aligned_delivered_stick_ = observation.average_delivered_stick;
    const float evidence = std::clamp(observation.reliability, 0.0f, 1.0f);
    confidence_ += 0.25f * (evidence - confidence_);

    const std::size_t minimum_samples = std::clamp<std::size_t>(
        config_.minimum_samples, 1, measurements_.size());
    if (measurement_count_ < minimum_samples) return true;

    float phase_scale_x = 1.f;
    auto robust = robust_measurement(phase_scale_x);
    const float maximum_motion = std::max(0.0f, config_.maximum_target_motion_stick);
    robust.x = std::clamp(robust.x, -maximum_motion, maximum_motion);
    robust.y = std::clamp(robust.y, -maximum_motion, maximum_motion);
    const bool sized = std::isfinite(observation.target_height_px) &&
        observation.target_height_px > 0.f && config_.maximum_hold_seconds > 0.f;
    float rise = std::max(0.f, config_.rise_slew_stick_per_second);
    float rise_y = rise;
    if (sized) {
        // A new acceleration estimate may displace prediction by at most one
        // observed body height over its existing hold horizon: d = a*t*t/2.
        // Height is projective scale on both axes; pose width is not distance.
        // This limits changes in predicted velocity, never sustained speed or
        // position correction. Camera work has already been removed above.
        const float hold = config_.maximum_hold_seconds;
        rise = std::min(rise, 2.f * observation.target_height_px /
            (response * hold * hold));
        rise_y = std::min(rise_y, 2.f * observation.target_height_px / (response_y * hold * hold));
    }
    float elapsed = observation.interval_seconds;
    if (!initialized_) {
        initialized_ = true;
        if (!sized) {
            filtered_motion_stick_ = robust;
            published_motion_x_ = robust.x * phase_scale_x;
            return true;
        }
        // The first published estimate must spend the same rise budget as
        // later estimates, including the capture time spent priming it.
        elapsed = 0.f;
        for (std::size_t i=0; i<measurement_count_; ++i) elapsed += intervals_[i];
    }
    filtered_motion_stick_.x = slew_axis(
        filtered_motion_stick_.x,
        robust.x,
        elapsed, rise);
    // Preserve signed motion in the filter's history. A timing hypothesis
    // may attenuate the current estimate, but cannot prime the next reversal.
    published_motion_x_ = filtered_motion_stick_.x;
    if (published_motion_x_ * robust.x > 0.f)
        published_motion_x_ *= phase_scale_x;
    filtered_motion_stick_.y = slew_axis(
        filtered_motion_stick_.y,
        robust.y,
        elapsed, rise_y);
    return true;
}

BodylockTargetMotionEstimate BodylockTargetMotionObserver::estimate(
    std::uint64_t target_id,
    double now_seconds) const noexcept {
    BodylockTargetMotionEstimate result{};
    result.response_px_per_stick_second = response_scale_;
    result.response_y_px_per_stick_second = response_scale_y_;
    result.accepted_samples = accepted_samples_;
    if (!initialized_ || target_id == 0 || target_id != target_id_ ||
        !std::isfinite(now_seconds) || last_capture_seconds_ <= 0.0 ||
        now_seconds < last_capture_seconds_ ||
        now_seconds - last_capture_seconds_ >
            static_cast<double>(std::max(
                0.0f, config_.maximum_hold_seconds))) {
        return result;
    }
    result.target_motion_stick = filtered_motion_stick_;
    result.target_motion_stick.x = published_motion_x_;
    result.aligned_delivered_stick = last_aligned_delivered_stick_;
    result.confidence = std::clamp(confidence_, 0.0f, 1.0f);
    result.current_cue_observation = last_observation_was_cue_;
    result.valid = pipeline_contract::finite(result.target_motion_stick) &&
        pipeline_contract::finite(result.aligned_delivered_stick);
    return result;
}

void BodylockTargetMotionObserver::begin_target(
    std::uint64_t target_id) noexcept {
    measurements_ = {};
    intervals_ = {};
    measurement_count_ = 0;
    measurement_write_index_ = 0;
    filtered_motion_stick_ = {};
    published_motion_x_ = 0.f;
    last_aligned_delivered_stick_ = {};
    target_id_ = target_id;
    last_capture_seconds_ = 0.0;
    confidence_ = 0.0f;
    accepted_samples_ = 0;
    initialized_ = false;
    last_observation_was_cue_ = false;
}

void BodylockTargetMotionObserver::reset() noexcept {
    begin_target(0);
}

pipeline_contract::Vec2f
BodylockTargetMotionObserver::robust_measurement(float& phase_scale_x) const noexcept {
    if (measurement_count_ == 0) return {};
    // A median of adjacent derivatives destroys their noise cancellation:
    // +epsilon then -epsilon no longer sums to zero. Integrate the aligned
    // displacements first; divide by actual elapsed capture time, not ticks.
    pipeline_contract::Vec2f displacement{}, peak{};
    float phase_displacement_x = 0.f;
    const float maximum_motion=std::max(0.f,config_.maximum_target_motion_stick);
    float elapsed=0.f;
    for (std::size_t age=0; age<measurement_count_ && elapsed<.025f; ++age) {
        const auto i=(measurement_write_index_+measurements_.size()-1-age)%measurements_.size();
        const float interval=std::min(intervals_[i],.025f-elapsed);
        const auto& sample = measurements_[i];
        const auto value = sample.measured;
        phase_displacement_x += sample.phase_adjustment_x * interval;
        displacement.x+=value.x*interval;
        displacement.y+=value.y*interval;
        peak.x=std::max(peak.x,std::abs(value.x));
        peak.y=std::max(peak.y,std::abs(value.y));
        elapsed+=interval;
    }
    // Use one saturation scale for all signed increments on an axis. Opposite
    // motion cancels exactly; saturation can reduce magnitude, never reverse
    // the integrated direction. Every retained derivative obeys the same
    // original limit, so an isolated jump cannot inject its full impulse into
    // sustaining motion. Ordinary unsaturated motion has scale one.
    // The exposure timing estimate can explain away observed horizontal travel.
    // Applying it to each frame separately can turn cancelling samples into pursuit.
    if (phase_displacement_x != 0.f && displacement.x != 0.f) {
        const float remaining = std::clamp(displacement.x + phase_displacement_x,
            std::min(0.f, displacement.x), std::max(0.f, displacement.x));
        phase_scale_x = remaining / displacement.x;
    }
    const float scale_x=peak.x>maximum_motion ? maximum_motion/peak.x : 1.f;
    const float scale_y=peak.y>maximum_motion ? maximum_motion/peak.y : 1.f;
    return {displacement.x/elapsed*scale_x,displacement.y/elapsed*scale_y};
}

float BodylockTargetMotionObserver::slew_axis(
    float current,
    float target,
    float dt_seconds, float rise_per_second) const noexcept {
    const bool reversing = current * target < 0.0f;
    const bool decaying = reversing || std::fabs(target) < std::fabs(current);
    const float rate = std::max(
        0.0f,
        decaying
            ? config_.decay_slew_stick_per_second
            : rise_per_second);
    const float effective_target = reversing ? 0.0f : target;
    const float step = rate * std::max(0.0f, dt_seconds);
    return current + std::clamp(
        effective_target - current, -step, step);
}

}  // namespace controller_native
