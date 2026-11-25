#include "incident_fixture_support.h"
#include "test_support/native_test_registry.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <string>

namespace {
using namespace controller_native;
constexpr int reverse_ms = 40;
constexpr int duration_ms = 200;
constexpr int actuator_delay_ms = 6;

struct Replay {
    std::array<float, duration_ms> camera{};
    int sustained_reverse_ms = -1;
};

Replay run(int capture_ms, float direction, bool zoom, bool moving) {
    auto config = incident_fixture::base_config(40, 150);
    config.ai_aim.normalized_assist_parameters = true;
    config.ai_aim.aim_response_initial_scale = 500;
    config.ai_aim.aim_response_effect_delay_ms = actuator_delay_ms;
    config.aim_response_curve.algorithm = AimResponseCurveAlgorithm::Linear;
    double now = 10;
    NativeGamepadController controller(config, &now);
    incident_fixture::TargetSpec target;
    target.observation_id = target.selector_generation = 1;
    target.has_enemy_cue = target.enemy_identity_confirmed = true;
    float world_x = direction * 8.f, camera = 0;
    std::array<float, actuator_delay_ms> pending{};
    Replay replay;
    int reversed_ticks = 0;
    bool saw_forward = false, saw_ads = false;
    auto input = incident_fixture::ads_input();
    input.left_trigger = 0;
    controller.build_output(input);
    input.left_trigger = 1;
    for (int tick = 0; tick < duration_ms; ++tick) {
        now = 10 + (tick + 1) * .001;
        const float applied = pending[tick % pending.size()];
        camera += .5f * applied;  // 500 unzoomed pixels per stick-second.
        if (moving && tick > 0)
            world_x += direction * (tick <= reverse_ms ? .18f : -.45f);
        if (tick % capture_ms == 0) {
            const float scale = zoom ? 1.f + .5f * std::min(tick / 80.f, 1.f) : 1.f;
            target.body_width = 56 * scale;
            target.body_height = 140 * scale;
            controller.submit_vision_snapshot(incident_fixture::observed_snapshot(
                target, tick / capture_ms + 1, now, (world_x - camera) * scale, 0.f, tick == 0));
        }
        const auto output = controller.build_output(input);
        if (!incident_fixture::finite_unit(output.right_x))
            throw std::runtime_error("ADS replay produced invalid horizontal output");
        pending[tick % pending.size()] = output.right_x;
        replay.camera[tick] = camera;
        const auto& plan = controller.last_target_plan();
        saw_ads |= plan.mode == pipeline_contract::ControlMode::AdsAcquire;
        if (tick >= capture_ms && (!plan.target_id || plan.selector_target_generation != 1))
            throw std::runtime_error("ADS replay lost its selected target");
        if (tick < reverse_ms && direction * applied > .01f) saw_forward = true;
        if (moving && tick >= reverse_ms) {
            reversed_ticks = direction * applied < -.01f ? reversed_ticks + 1 : 0;
            if (reversed_ticks == capture_ms && replay.sustained_reverse_ms < 0)
                replay.sustained_reverse_ms = tick - capture_ms + 1 - reverse_ms;
        }
    }
    if (!saw_ads || !saw_forward)
        throw std::runtime_error("ADS replay did not acquire and start moving before reversal");
    return replay;
}

void zoom_and_reversal(const native_test::TestContext& context) {
    std::filesystem::create_directories(context.artifact_directory);
    std::ofstream report(context.artifact_path("ads-zoom.csv"));
    report << "capture_ms,direction,peak_extra_camera_px,sustained_reverse_ms\n";
    for (int interval : {6, 10}) {
        for (float direction : {-1.f, 1.f}) {
            const auto plain = run(interval, direction, false, false);
            const auto stationary = run(interval, direction, true, false);
            const auto reversing = run(interval, direction, true, true);
            float peak = 0;
            for (int tick = 0; tick < duration_ms; ++tick)
                peak = std::max(peak, std::fabs(stationary.camera[tick] - plain.camera[tick]));
            report << interval << ',' << direction << ',' << peak << ','
                   << reversing.sustained_reverse_ms << std::endl;
            // dev 5f745663, both mirrors. Allow one unzoomed pixel or one
            // additional capture respectively; the two losses cannot offset.
            const float peak_limit = (interval == 6 ? .852f : .717f) + 1.f;
            const int reverse_limit = (interval == 6 ? 28 : 31) + interval;
            const auto where = " (capture " + std::to_string(interval) +
                " ms, direction " + std::to_string(direction) + ")";
            if (peak > peak_limit)
                throw std::runtime_error("ADS static zoom extra camera displacement " +
                    std::to_string(peak) + " px exceeds " + std::to_string(peak_limit) + where);
            if (reversing.sustained_reverse_ms < 0 || reversing.sustained_reverse_ms > reverse_limit)
                throw std::runtime_error("ADS sustained camera reversal " +
                    std::to_string(reversing.sustained_reverse_ms) + " ms, deadline " +
                    std::to_string(reverse_limit) + where);
        }
    }
}
}

void register_ads_zoom_replay_tests(native_test::Registry& registry) {
    registry.add_context_case("BaseAds", "zoom_stationary_and_target_reversal", zoom_and_reversal);
}
