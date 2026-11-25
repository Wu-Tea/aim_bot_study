#include "controller_native/incident_fixture_support.h"
#include "controller_native/manual_stick_translation.h"
#include "controller_native/output_composer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace controller_native;
namespace fixture = controller_native::incident_fixture;

namespace {
GamepadRuntimeConfig config() {
    auto cfg = fixture::base_config(40, 150);
    cfg.ai_aim.normalized_assist_parameters = true;
    cfg.ai_aim.aim_response_initial_scale = 500;
    cfg.ai_aim.aim_response_effect_delay_ms = 6;
    cfg.aim_response_curve.algorithm = AimResponseCurveAlgorithm::Linear;
    return cfg;
}

fixture::TargetSpec person() {
    fixture::TargetSpec target;
    target.observation_id = target.selector_generation = 1;
    target.has_enemy_cue = target.enemy_identity_confirmed = true;
    return target;
}

// Fixed images and zero delivered camera work in every arm. Only independent
// background translation changes between the camera and target explanations.
void replay(const std::string& source, char axis, int sign, int interval, int onset,
            const std::string& trajectory) {
    auto cfg = config();
    double now = 10;
    NativeGamepadController controller(cfg, &now);
    OutputComposer composer(cfg.output_transfer, controller_response_curve(cfg));
    auto input = fixture::ads_input();
    auto target = person();
    float previous = 0;
    for (int t = 0; t <= onset + 150; ++t) {
        now = 10 + t * .001;
        input.left_trigger = t >= 10;
        controller.begin_tick(input, t + 1);
        const int capture = t - 2;  // Same 2 ms from capture to delivery in each arm.
        const bool fresh = capture >= 0 && capture % interval == 0;
        float delta = previous;
        if (fresh) {
            const int since = std::max(0, capture - onset);
            delta = sign * .65f * std::min(since, 40);
            if (trajectory == "rest") delta = 0;
            if (trajectory == "return") delta -= sign * .65f * std::clamp(since - 40, 0, 40);
            auto frame = 1 + capture / interval;
            const float initial_x = onset == 25 ? 16.f : 0.f;
            auto snap = fixture::observed_snapshot(target, frame, 10 + capture * .001,
                initial_x + (axis == 'x' ? delta : 0), axis == 'y' ? delta : 0, frame == 1);
            snap.ready_time_seconds = now;
            snap.scene_motion.previous_frame = frame - 1;
            snap.scene_motion.translation = source == "camera" && axis == 'x' ? delta - previous : 0;
            controller.submit_vision_snapshot(snap);
            previous = delta;
        }
        const auto frame = controller.resolve_control_frame();
        if (composer.compose(frame) != OutputComposeStatus::Ok) throw std::runtime_error("compose failed");
        const auto output = *composer.finalized_output();
        controller.observe_composed_output(output);
        auto delivered = output;
        delivered.right_x = delivered.right_y = 0;
        controller.observe_delivered_output(delivered, true, now);
        const auto& component = controller.last_output_components();
        const auto& plan = controller.last_target_plan();
        const float requested = axis == 'x' ? component.requested_assist_stick.x : component.requested_assist_stick.y;
        const float final = axis == 'x' ? output.right_x : output.right_y;
        if (!std::isfinite(requested) || !fixture::finite_unit(final)) throw std::runtime_error("invalid output");
        std::cout << axis << ',' << source << ',' << trajectory << ',' << interval << ',' << sign << ','
                  << onset << ',' << t << ',' << fresh << ',' << delta << ',' << int(plan.mode) << ','
                  << plan.selector_target_generation << ',' << component.scene_motion_x_used << ','
                  << requested << ',' << final << '\n';
    }
}

void acquisition(int interval, int sign, int speed_x, int speed_y) {
    auto cfg = config();
    double now = 10;
    NativeGamepadController controller(cfg, &now);
    auto input = fixture::ads_input();
    input.left_trigger = 0;
    controller.build_output(input);
    input.left_trigger = 1;
    const auto target = person();
    std::array<GamepadOutputState, 6> pending{};
    float camera_x = 0, camera_y = 0;
    int first = -1, exits = 0;
    bool inside = false;
    for (int t = 0; t <= 575; ++t) {
        now = 10 + (t + 1) * .001;
        auto& applied = pending[t % pending.size()];
        camera_x += .5f * applied.right_x;
        camera_y -= .5f * applied.right_y;
        float dx = sign * (55.f + t * speed_x * .001f) - camera_x;
        float dy = sign * t * speed_y * .001f - camera_y;
        if (t % interval == 0)
            controller.submit_vision_snapshot(fixture::observed_snapshot(target, t / interval + 1,
                                                                         now, dx, dy, t == 0));
        applied = controller.build_output(input);
        if (!fixture::finite_unit(applied.right_x) || !fixture::finite_unit(applied.right_y))
            throw std::runtime_error("invalid acquisition output");
        const bool in_circle = std::hypot(dx,dy) <= 5.f;
        if (in_circle && first < 0) first = t;
        if (inside && !in_circle) ++exits;
        inside = in_circle;
    }
    std::cout << interval << ',' << sign << ',' << speed_x << ',' << speed_y << ',' << first << ',' << exits << '\n';
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::string task = argv[1];
    if (task == "acquisition") {
        std::cout << "interval,sign,speed_x,speed_y,first_entry_ms,exits\n";
        for (int interval : {6, 10}) for (int sign : {-1, 1}) {
            acquisition(interval, sign, 0, 0);
            acquisition(interval, sign, 0, 90);
            acquisition(interval, sign, 90, 0);
        }
    } else if (task == "horizontal" || task == "vertical") {
        std::cout << "axis,source,trajectory,interval,sign,onset,t,fresh,offset,mode,generation,used,request,final\n";
        for (int onset : {25, 245}) for (int interval : {6, 10}) for (int sign : {-1, 1})
            for (const auto* source : {"camera", "target"}) for (const auto* path : {"rest","hold","return"})
                replay(source, task == "horizontal" ? 'x' : 'y', sign, interval, onset, path);
    } else return 2;
    return !std::cout.good();
}
