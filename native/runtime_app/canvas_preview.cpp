// Offline canvas plant. Only the production controller core is linked.
#include "controller_native/native_gamepad_controller.h"
#include "controller_native/manual_stick_translation.h"
#include "pipeline_contract/target_acquisition.h"
#include "live_control_policy.h"

#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {
struct Scene {
    double x, y, cx, cy, width, height;
    int direction;
    bool held;
};

class CanvasPreview {
public:
    CanvasPreview(controller_native::RuntimeConfig config, Scene scene)
        : config_(std::move(config)), scene_(scene), controller_(config_.gamepad, &now_) {
        input_.connected = true;
        // Follow starts with LT already held before the canvas target appears.
        input_.left_trigger = scene_.held ? 1.f : 0.f;
        controller_.build_output(input_);
        if (scene_.held) {
            now_ += (config_.gamepad.ai_aim.ads_snap_window_ms +
                     config_.gamepad.ai_aim.ads_target_wait_ms +
                     config_.gamepad.ai_aim.ads_extension_budget_ms) / 1000.0 + 0.1;
            controller_.build_output(input_);
        }
        input_.left_trigger = 1.f;
        next_capture_ = next_control_ = now_;
    }
    double control_rate() const { return config_.vision.capture_fps * 0.8; }

    void advance(double elapsed, double speed, bool random_direction = false) {
        const double end = now_ + elapsed;
        while (now_ < end) {
            const double at = std::min({next_capture_, next_control_, end});
            const double dt = at - now_;
            if (speed > 0) {
                const double edge_x = std::min(config_.vision.capture_width * .42, 340.);
                if (!random_direction) {
                    random_active_ = false;
                    scene_.x += scene_.direction * speed * dt;
                    if (scene_.x > edge_x) { scene_.x = edge_x; scene_.direction = -1; }
                    if (scene_.x < -edge_x) { scene_.x = -edge_x; scene_.direction = 1; }
                } else {
                    const double edge_y = std::min(config_.vision.capture_height * .42, 240.);
                    if (!random_active_ || turn_timer_ <= 0.) {
                        pick_random_heading(!random_active_);
                    }
                    scene_.x += random_vx_ * speed * dt;
                    scene_.y += random_vy_ * speed * dt;
                    turn_timer_ -= dt;
                    if (scene_.x > edge_x) { scene_.x = edge_x; random_vx_ = -std::abs(random_vx_); }
                    if (scene_.x < -edge_x) { scene_.x = -edge_x; random_vx_ = std::abs(random_vx_); }
                    if (scene_.y > edge_y) { scene_.y = edge_y; random_vy_ = -std::abs(random_vy_); }
                    if (scene_.y < -edge_y) { scene_.y = -edge_y; random_vy_ = std::abs(random_vy_); }
                    scene_.direction = random_vx_ < 0. ? -1 : 1;
                }
            } else if (!random_direction) {
                random_active_ = false;
            }
            scene_.cx += camera_velocity_.x * dt;
            scene_.cy -= camera_velocity_.y * dt;
            now_ = at;
            if (at == next_capture_) {
                observe();
                next_capture_ += 1.0 / config_.vision.capture_fps;
            }
            if (at == next_control_) {
                output_ = controller_.build_output(input_);
                const auto camera = controller_.delivered_camera_response();
                response_ = camera.fraction;
                camera_velocity_ = {response_.x * camera.full_speed_px_per_second,
                                    response_.y * camera.full_speed_y_px_per_second};
                ++ticks_;
                next_control_ += 1.0 / control_rate();
            }
        }
        std::cout << '[' << scene_.x << ',' << scene_.y << ',' << scene_.cx << ',' << scene_.cy
                  << ',' << output_.right_x << ',' << output_.right_y << ',' << scene_.direction
                  << ",\"" << controller_.last_ai_aim_mode() << "\"," << ticks_
                  << ',' << response_.x << ',' << response_.y;
        const auto requested = controller_.last_output_components().requested_assist_stick;
        const auto assist = controller_native::forward_aim_response_curve(
            {requested.x, requested.y}, controller_native::controller_response_curve(config_.gamepad));
        std::cout << ',' << assist.x << ',' << assist.y << ']' << std::endl;
    }
private:
    void pick_random_heading(bool initial) {
        constexpr double kTwoPi = 6.28318530717958647692;
        std::uniform_real_distribution<double> unit(0.0, 1.0);
        double angle = 0.0;
        if (initial) {
            do {
                angle = unit(rng_) * kTwoPi;
            } while (std::abs(std::sin(angle)) < 0.35);
        } else {
            const double delta = 0.65 + unit(rng_) * (2.5 - 0.65);
            const double sign = unit(rng_) < 0.5 ? -1.0 : 1.0;
            angle = std::atan2(random_vy_, random_vx_) + sign * delta;
        }
        random_vx_ = std::cos(angle);
        random_vy_ = std::sin(angle);
        turn_timer_ = 0.55 + unit(rng_) * (1.35 - 0.55);
        random_active_ = true;
    }
    void observe() {
        using namespace pipeline_contract;
        const auto& v = config_.vision;
        controller_native::ControllerVisionSnapshot s;
        s.frame_updated = s.selector_identity_protocol = true;
        s.frame_id = ++frame_;
        s.capture_time_seconds = s.ready_time_seconds = now_;
        auto& state = s.state;
        state.screen_center_x = v.capture_width * .5f;
        state.screen_center_y = v.capture_height * .5f;
        state.fresh_observation = true;
        const float dx = static_cast<float>(scene_.x - scene_.cx);
        const float dy = static_cast<float>(scene_.y - scene_.cy);
        const float w = static_cast<float>(scene_.width), h = static_cast<float>(scene_.height);
        if (v.enabled && std::abs(dx) <= state.screen_center_x && std::abs(dy) <= state.screen_center_y &&
            body_geometry_admitted(w, h, v.capture_width, v.capture_height, true)) {
            const auto g = body_aim_geometry(0, 0, w, h, v.target_height_ratio, v.target_wide_low_height_ratio);
            const float x = state.screen_center_x + dx, y = state.screen_center_y + dy;
            const float left = x - g.aim_x, top = y - g.aim_y;
            VisionCandidateSnapshot c;
            c.valid = c.has_aim_point = c.has_aim_region = true;
            c.id = 1;
            c.confidence = 1.f;
            // The synthetic subject carries the configured enemy marker when
            // marker recognition is enabled. Mirror the selector's evidence.
            c.color_classified = v.enemy_cue_enabled;
            c.color_bonus = v.enemy_cue_enabled ? 1.f : 0.f;
            s.enemy_cue_current = state.enemy_cue_current = v.enemy_cue_enabled;
            s.enemy_identity_confirmed = state.enemy_identity_confirmed = v.enemy_cue_enabled;
            c.suggested_authority_state = common_native::TargetAuthorityState::StrongAssist;
            c.aim_point_px = {x, y};
            c.body_box_px = {left, top, w, h};
            c.aim_region_px = {left + g.left, top + g.top, g.right - g.left, g.bottom - g.top};
            c.aim_region_source = AimRegionSource::BodyBoxFallback;
            s.candidates.push_back(c);
            s.selected_observation_id = s.selector_target_generation = 1;
            state.has_target = state.has_body_box = state.aim_authority = true;
            state.target_x = x; state.target_y = y;
            state.dx = dx; state.dy = dy;
            state.body_x1 = left; state.body_y1 = top;
            state.body_x2 = left + w; state.body_y2 = top + h;
            state.observed_at_seconds = now_;
            state.target_tier = "observed_strong";
        }
        controller_.submit_vision_snapshot(s);
    }
    controller_native::RuntimeConfig config_;
    Scene scene_;
    double now_ = 1.0, next_capture_ = 0, next_control_ = 0;
    std::uint64_t frame_ = 0, ticks_ = 0;
    controller_native::NativeGamepadController controller_;
    controller_native::PhysicalGamepadState input_{};
    controller_native::GamepadOutputState output_{};
    pipeline_contract::Vec2f camera_velocity_{};
    pipeline_contract::Vec2f response_{};
    bool random_active_ = false;
    double random_vx_ = 1.0, random_vy_ = 0.0, turn_timer_ = 0.0;
    std::mt19937_64 rng_{static_cast<std::uint64_t>(std::random_device{}()) ^
                         static_cast<std::uint64_t>(
                             std::chrono::high_resolution_clock::now().time_since_epoch().count())};
};
}

int wmain(int argc, wchar_t** argv) {
    try {
        if (argc != 2) throw std::runtime_error("Expected a preview configuration");
        auto config = runtime_app::live_control_config(controller_native::load_runtime_config(argv[1]));
        Scene s{};
        std::string init_line;
        if (!std::getline(std::cin, init_line)) throw std::runtime_error("Invalid canvas scene");
        std::istringstream init_stream(init_line);
        if (!(init_stream >> s.x >> s.y >> s.cx >> s.cy >> s.width >> s.height >> s.direction >> s.held) ||
            !(s.width > 0 && s.height > 0) || std::abs(s.direction) != 1 || config.vision.capture_fps < 1)
            throw std::runtime_error("Invalid canvas scene");
        CanvasPreview preview(std::move(config), s);
        std::cout << std::setprecision(17) << preview.control_rate() << std::endl;
        std::string step_line;
        while (std::getline(std::cin, step_line)) {
            if (step_line.empty()) continue;
            std::istringstream step_stream(step_line);
            double dt = 0, speed = 0;
            int motion = 0;
            if (!(step_stream >> dt >> speed))
                throw std::runtime_error("Invalid canvas step");
            if (step_stream >> motion) {
                std::string extra;
                if ((motion != 0 && motion != 1) || (step_stream >> extra))
                    throw std::runtime_error("Invalid canvas step");
            }
            if (!(dt > 0 && dt <= .25 && speed >= 0 && speed <= 400))
                throw std::runtime_error("Invalid canvas step");
            preview.advance(dt, speed, motion == 1);
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << std::endl;
        return 1;
    }
}
