#include "pipeline_contract/marker_palette.h"
#include "runtime_config.h"
#include "bodylock_feedback_geometry.h"
#include "ads_acquisition_controller.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <unordered_set>
#include <vector>

namespace controller_native {

namespace {

std::string trim(std::string value) {
    auto is_not_space = [](unsigned char ch) {
        return !std::isspace(ch);
    };
    value.erase(value.begin(), std::find_if(value.begin(), value.end(), is_not_space));
    value.erase(std::find_if(value.rbegin(), value.rend(), is_not_space).base(), value.end());
    return value;
}

std::string strip_comment(const std::string& line) {
    bool in_string = false;
    for (std::size_t index = 0; index < line.size(); ++index) {
        const char ch = line[index];
        if (ch == '"' && (index == 0 || line[index - 1] != '\\')) {
            in_string = !in_string;
        }
        if (ch == '#' && !in_string) {
            return line.substr(0, index);
        }
    }
    return line;
}

std::string parse_string_value(std::string value) {
    value = trim(std::move(value));
    if (!value.empty() && (value.front() == '"' || value.back() == '"') &&
        (value.size() < 2 || value.front() != '"' || value.back() != '"'))
        throw std::runtime_error("unterminated quoted configuration value");
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
        return value.substr(1, value.size() - 2);
    }
    return value;
}

bool parse_bool_value(const std::string& value) {
    std::string normalized = trim(value);
    std::transform(normalized.begin(), normalized.end(), normalized.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    if (normalized == "true" || normalized == "1" || normalized == "yes" || normalized == "on") return true;
    if (normalized == "false" || normalized == "0" || normalized == "no" || normalized == "off") return false;
    throw std::runtime_error("invalid boolean value: " + value);
}

int parse_int_value(const std::string& value) {
    const auto text = trim(value);
    std::size_t used = 0;
    try {
        const int parsed = std::stoi(text, &used);
        if (used == text.size()) return parsed;
    } catch (const std::logic_error&) {
        throw std::runtime_error("invalid integer value: " + value);
    }
    throw std::runtime_error("invalid integer value: " + value);
}

unsigned int parse_uint_value(const std::string& value) {
    const int parsed = parse_int_value(value);
    if (parsed < 0) throw std::runtime_error("negative unsigned value: " + value);
    return static_cast<unsigned int>(parsed);
}

float parse_float_value(const std::string& value) {
    const auto text = trim(value);
    std::size_t used = 0;
    try {
        const float parsed = std::stof(text, &used);
        if (used == text.size() && std::isfinite(parsed)) return parsed;
    } catch (const std::logic_error&) {
        throw std::runtime_error("invalid finite number: " + value);
    }
    throw std::runtime_error("invalid finite number: " + value);
}

void apply_runtime_vision_value(
    VisionRuntimeConfig& config,
    const std::string& key,
    const std::string& value) {
    if (key == "enabled") {
        config.enabled = parse_bool_value(value);
    } else if (key == "crop_width" || key == "capture_width") {
        config.capture_width = parse_int_value(value);
    } else if (key == "crop_height" || key == "capture_height") {
        config.capture_height = parse_int_value(value);
    } else if (key == "tensor_width") {
        config.tensor_width = parse_int_value(value);
    } else if (key == "tensor_height") {
        config.tensor_height = parse_int_value(value);
    } else if (key == "require_isotropic_resize") {
        config.require_isotropic_resize =
            parse_bool_value(value);
    } else if (key == "dynamic_viewport_enabled") {
        config.dynamic_viewport_enabled =
            parse_bool_value(value);
    } else if (key == "viewport_precision_width") {
        config.viewport_precision_width =
            parse_int_value(value);
    } else if (key == "viewport_precision_height") {
        config.viewport_precision_height =
            parse_int_value(value);
    } else if (key == "viewport_normal_width") {
        config.viewport_normal_width =
            parse_int_value(value);
    } else if (key == "viewport_normal_height") {
        config.viewport_normal_height =
            parse_int_value(value);
    } else if (key == "viewport_rescue_width") {
        config.viewport_rescue_width =
            parse_int_value(value);
    } else if (key == "viewport_rescue_height") {
        config.viewport_rescue_height =
            parse_int_value(value);
    } else if (key == "viewport_prediction_ms") {
        config.viewport_prediction_ms =
            parse_float_value(value);
    } else if (key == "capture_fps") {
        config.capture_fps = parse_int_value(value);
    } else if (key == "idle_capture_fps") {
        config.idle_capture_fps = parse_int_value(value);
    } else if (key == "aim_release_hold_ms") {
        config.aim_release_hold_ms = parse_int_value(value);
    } else if (key == "keepwarm_when_idle") {
        config.keepwarm_when_idle = parse_bool_value(value);
    } else if (key == "friendly_filter_enabled") {
        config.friendly_filter_enabled = parse_bool_value(value);
    } else if (key == "enemy_cue_enabled") {
        config.enemy_cue_enabled = parse_bool_value(value);
    } else if (key == "enemy_marker_color") {
        config.enemy_marker_color = parse_string_value(value);
    } else if (key == "friendly_marker_color") {
        config.friendly_marker_color = parse_string_value(value);
    } else if (key == "target_height_ratio") {
        config.target_height_ratio = parse_float_value(value);
    } else if (key == "target_wide_low_height_ratio") {
        config.target_wide_low_height_ratio = parse_float_value(value);
    } else if (key == "cue_pickup_offset_y_px") {
        config.cue_pickup_offset_y_px = parse_float_value(value);
    } else if (key == "color_readback_mode") {
        config.color_readback_mode = parse_string_value(value);
    } else if (key == "model_path") {
        config.model_path = parse_string_value(value);
    } else if (key == "fallback_model_path") {
        config.fallback_model_path = parse_string_value(value);
    } else if (key == "quit_key") {
        config.quit_key = parse_string_value(value);
    } else if (key == "native_cue_sidecar") {
        config.native_cue_sidecar = parse_bool_value(value);
    } else if (key == "perf_log") {
        config.perf_log = parse_bool_value(value);
    } else if (key == "gpu_service_enabled") {
        config.gpu_service_enabled = parse_bool_value(value);
    } else if (key == "fusion_enabled") {
        config.fusion_enabled = parse_bool_value(value);
    } else if (key == "fusion_session") {
        config.fusion_session = parse_string_value(value);
    } else if (key == "fusion_show_all_detections") {
        config.fusion_show_all_detections =
            parse_bool_value(value);
    }
}

bool is_known_key(const std::string& section, const std::string& key) {
    static const std::unordered_set<std::string> runtime_keys{"profile"};
    static const std::unordered_set<std::string> vision_keys{
        "enabled",
        "friendly_filter_enabled", "enemy_cue_enabled", "enemy_marker_color", "friendly_marker_color", "target_height_ratio", "target_wide_low_height_ratio", "cue_pickup_offset_y_px",
        "crop_width", "capture_width", "crop_height", "capture_height",
        "tensor_width", "tensor_height", "require_isotropic_resize", "capture_fps",
        "dynamic_viewport_enabled", "viewport_precision_width",
        "viewport_precision_height", "viewport_normal_width",
        "viewport_normal_height", "viewport_rescue_width",
        "viewport_rescue_height", "viewport_prediction_ms",
        "idle_capture_fps", "keepwarm_when_idle", "aim_release_hold_ms", "color_readback_mode", "model_path", "fallback_model_path",
        "quit_key", "native_cue_sidecar", "perf_log", "gpu_service_enabled",
        "fusion_enabled", "fusion_session", "fusion_show_all_detections"};
    static const std::unordered_set<std::string> telemetry_keys{
        "enabled", "directory", "manual_controller_hz", "queue_capacity",
        "rotate_size_mb", "max_files"};
    static const std::unordered_set<std::string> performance_keys{
        "enabled", "interval_ms", "directory", "stdout_enabled"};
    static const std::unordered_set<std::string> scheduler_keys{
        "controller_tick_hz", "mode", "spin_tail_us", "efficiency_core_affinity",
        "efficiency_core_count"};
    static const std::unordered_set<std::string> input_keys{
        "auto_detect", "controller_index", "rb_counts_as_aiming", "device_id", "device_name"};
    static const std::unordered_set<std::string> output_keys{"enabled", "validation_mode"};
    static const std::unordered_set<std::string> mouse_keys{
        "independent_response",
#define MOUSE_RESPONSE_FIELD(KEY, DEFAULT, MIN, MAX) #KEY,
#include "mouse_response_fields.inc"
#undef MOUSE_RESPONSE_FIELD
        "speed", "breakaway", "bodylock_deadzone", "dpi", "sensitivity", "fov", "ads_multiplier",
        "bodylock_range_px", "bodylock_accel_ms", "bodylock_decel_ms", "bodylock_point_tolerance_px",
        "recoil_enabled", "recoil_counts_per_second", "recoil_require_ads", "log_enabled", "log_directory", "log_max_mb"};
    static const std::unordered_set<std::string> tracker_keys{
        "aim_height_ratio", "max_observation_age_ms"};
    static const std::unordered_set<std::string> aim_response_curve_keys{
        "algorithm", "calibration_reference_stick", "custom_points", "input_start", "input_end", "output_start", "output_end"};
    static const std::unordered_set<std::string> output_transfer_keys{
        "enabled", "axial", "deadzone", "outer_deadzone", "game_exponent", "response_model", "custom_points", "curve_name", "input_start", "input_end", "output_start", "output_end"};
    static const std::unordered_set<std::string> ads_keys{
        "strength_scale", "vertical_strength_scale", "activation_radius_px",
        "pickup_base_radius_px",
        "scope_ready_trigger", "snap_duration_ms",
        "completion_radius_px", "completion_fresh_frames",
        "target_wait_ms", "extension_budget_ms", "max_acquisition_ms"};
    static const std::unordered_set<std::string> bodylock_keys{
        "strength", "vertical_strength", "activation_range_px", "tolerance_px"};
    static const std::unordered_set<std::string> gamepad_keys{
        "auto_fire_output", "rb_counts_as_aiming", "xinput_auto_detect",
        "xinput_user_index"};
    static const std::unordered_set<std::string> auto_fire_keys{
        "fire_output", "manual_fire_input", "manual_fire_activates_ai_aim", "aim_only",
        "max_source_age_ms", "require_aim_ready",
        "manual_takeover_release_seconds", "manual_takeover_resume_delay_seconds"};
    static const std::unordered_set<std::string> enemy_mark_keys{
        "enabled", "l3_cooldown_ms", "lt_cooldown_ms"};
    static const std::unordered_set<std::string> recoil_keys{
        "enabled", "feedback_amount", "feedback_min_amount", "feedback_max_amount",
        "hipfire_multiplier"};
    static const std::unordered_set<std::string> ai_aim_keys{
        "ai_delta_gain", "hipfire_multiplier", "target_max_age_ms", "ads_activation_radius_px",
        "ads_pickup_base_radius_px", "ads_scope_ready_trigger", "ads_snap_window_ms",
        "ads_snap_max_ai_force", "ads_snap_max_ai_force_y",
        "ads_completion_radius_px", "ads_completion_fresh_frames",
        "ads_target_wait_ms", "ads_extension_budget_ms",
        // Legacy key retained for old generated configs; it maps only to the
        // extension budget and is never reused as the wait deadline.
        "ads_max_acquisition_ms",
        "auto_fire_ready_error_px", "auto_fire_ready_frames",
        "auto_fire_ready_max_ai_stick", "cue_hold_body_lock_force_scale",
        "cue_hold_full_force_min_target_height_ratio",
        "body_lock_max_ai_force", "body_lock_max_ai_force_y",
        "body_lock_box_tolerance_px", "body_lock_activation_box_px",
        "aim_response_effect_delay_ms", "aim_response_initial_scale",
        "body_free_initial_scale", "body_vertical_initial_scale", "body_slow_initial_scale", "aim_response_learning_enabled",
        "ads_free_initial_scale", "ads_vertical_initial_scale", "ads_slow_initial_scale",
        "desired_point_traversal_ms", "desired_point_boundary_exit_ms",
        "visual_authority_enabled"};
#define NATIVE_EDITABLE_FLOAT(SECTION, KEY, MEMBER, NAME, DEFAULT, MIN, MAX, HOT, RETAIN) if (section == SECTION && key == KEY) return true;
#include "editable_float_parameters.inc"
#undef NATIVE_EDITABLE_FLOAT
    if (section == "gamepad.touch_sequence")
        return key == "upper" || key == "lower" || key == "gap_ms" || key == "upper_repeat" ||
            key == "lower_repeat";
    if (section == "runtime") return runtime_keys.count(key) != 0;
    if (section == "runtime.vision") return vision_keys.count(key) != 0;
    if (section == "runtime.telemetry") return telemetry_keys.count(key) != 0;
    if (section == "runtime.performance") return performance_keys.count(key) != 0;
    if (section == "runtime.scheduler") return scheduler_keys.count(key) != 0;
    if (section == "runtime.input") return input_keys.count(key) != 0;
    if (section == "runtime.output") return output_keys.count(key) != 0;
    if (section == "mouse") return mouse_keys.count(key) != 0;
    if (section == "gamepad.tracker") return tracker_keys.count(key) != 0;
    if (section == "gamepad.aim_response_curve")
        return aim_response_curve_keys.count(key) != 0;
    if (section == "gamepad.output_transfer")
        return output_transfer_keys.count(key) != 0;
    if (section == "gamepad.ads") return ads_keys.count(key) != 0;
    if (section == "gamepad.bodylock") return bodylock_keys.count(key) != 0;
    if (section == "gamepad") return key == "follow_response_curve";
    if (section == "runtime.gamepad") return gamepad_keys.count(key) != 0;
    if (section == "gamepad.enemy_mark") return enemy_mark_keys.count(key) != 0;
    if (section == "gamepad.detection_haptics") return key == "enabled";
    if (section == "gamepad.auto_fire") return auto_fire_keys.count(key) != 0;
    if (section == "gamepad.ai_aim") return ai_aim_keys.count(key) != 0;
    if (section == "gamepad.recoil") return recoil_keys.count(key) != 0;
    return false;
}

void apply_profile(RuntimeConfig& config, const std::string& profile) {
    if (profile == "performance") {
        config.vision.capture_fps = 240;
        config.vision.idle_capture_fps = 60;
    } else if (profile == "balanced") {
        config.vision.capture_fps = 160;
        config.vision.idle_capture_fps = 60;
    } else if (profile == "low_latency") {
        config.vision.capture_fps = 200;
        config.vision.idle_capture_fps = 60;
    } else if (profile == "legacy") {
        return;
    } else {
        throw std::runtime_error(
            "invalid runtime profile '" + profile +
            "'; available profiles: performance, balanced, low_latency");
    }
    config.profile = profile;
    config.vision.keepwarm_when_idle = true;
    config.effective_sources["runtime.profile"] = "user";
    config.effective_sources["runtime.vision.capture_fps"] = "profile";
    config.effective_sources["runtime.vision.idle_capture_fps"] = "profile";
    config.effective_sources["runtime.vision.keepwarm_when_idle"] = "profile";
}

void apply_runtime_gamepad_value(
    GamepadRuntimeConfig& config,
    const std::string& key,
    const std::string& value) {
    if (key == "follow_response_curve") {
        if (value != "true" && value != "false")
            throw std::runtime_error("gamepad.follow_response_curve must be true or false");
        config.follow_response_curve = parse_bool_value(value);
    } else if (key == "auto_fire_output") {
        config.auto_fire_output = parse_string_value(value);
        config.auto_fire.fire_output = config.auto_fire_output;
    } else if (key == "rb_counts_as_aiming") {
        config.rb_counts_as_aiming = parse_bool_value(value);
    } else if (key == "xinput_auto_detect") {
        config.xinput_auto_detect = parse_bool_value(value);
    } else if (key == "xinput_user_index") {
        config.xinput_user_index = parse_uint_value(value);
    }
}

void apply_gamepad_auto_fire_value(
    GamepadAutoFireConfig& config,
    const std::string& key,
    const std::string& value) {
    if (key == "fire_output") {
        config.fire_output = parse_string_value(value);
    } else if (key == "manual_fire_input") {
        config.manual_fire_input = parse_string_value(value);
    } else if (key == "manual_fire_activates_ai_aim") {
        config.manual_fire_activates_ai_aim = parse_bool_value(value);
    } else if (key == "aim_only") {
        config.aim_only = parse_bool_value(value);
    } else if (key == "max_source_age_ms") {
        config.max_source_age_ms = parse_float_value(value);
    } else if (key == "require_aim_ready") {
        config.require_aim_ready = parse_bool_value(value);
    } else if (key == "manual_takeover_release_seconds") {
        config.manual_takeover_release_seconds =
            parse_float_value(value);
    } else if (key == "manual_takeover_resume_delay_seconds") {
        config.manual_takeover_resume_delay_seconds =
            parse_float_value(value);
    }
}

void apply_gamepad_aim_response_curve_value(
    AimResponseCurveConfig& config,
    const std::string& key,
    const std::string& value) {
    if (key == "algorithm") {
        const std::string name = parse_string_value(value);
        AimResponseCurveAlgorithm algorithm{};
        if (!try_parse_aim_response_curve_algorithm(name, algorithm)) {
            throw std::runtime_error(
                "invalid gamepad.aim_response_curve.algorithm '" + name +
                "'; expected linear|cod_dynamic_legacy_lut|custom_lut");
        }
        config.algorithm = algorithm;
    } else if (key == "calibration_reference_stick") {
        config.calibration_reference_stick = parse_float_value(value);
    } else if (key == "input_start") { config.input_start = parse_float_value(value);
    } else if (key == "input_end") { config.input_end = parse_float_value(value);
    } else if (key == "output_start") { config.output_start = parse_float_value(value);
    } else if (key == "output_end") { config.output_end = parse_float_value(value);
    } else if (key == "custom_points") {
        const auto text = parse_string_value(value);
        std::istringstream points(text);
        std::string pair;
        config.custom_count = 0;
        if (text.empty() || text.back() == ';') throw std::runtime_error("invalid custom curve points");
        while (std::getline(points, pair, ';')) {
            const auto separator = pair.find(':');
            if (separator == std::string::npos || config.custom_count == config.custom_stick.size())
                throw std::runtime_error("custom curve requires 2..128 x:y points");
            std::size_t used_x = 0, used_y = 0;
            float x = 0, y = 0;
            try {
                x = std::stof(pair.substr(0, separator), &used_x);
                y = std::stof(pair.substr(separator + 1), &used_y);
            } catch (...) { throw std::runtime_error("invalid custom curve number"); }
            if (used_x != separator || used_y != pair.size() - separator - 1)
                throw std::runtime_error("invalid custom curve point format");
            config.custom_stick[config.custom_count] = x;
            config.custom_response[config.custom_count++] = y;
        }
    }
}

void apply_gamepad_ai_aim_value(
    GamepadAiAimConfig& config,
    const std::string& key,
    const std::string& value) {
    if (key == "hipfire_multiplier") {
        config.hipfire_multiplier = parse_float_value(value);
    } else if (key == "ai_delta_gain") {
        config.ai_delta_gain = parse_float_value(value);
    } else if (key == "target_max_age_ms") {
        config.target_max_age_ms = parse_float_value(value);
    } else if (key == "ads_activation_radius_px") {
        config.ads_activation_radius_px =
            parse_float_value(value);
    } else if (key == "ads_pickup_base_radius_px") {
        config.ads_pickup_base_radius_px =
            parse_float_value(value);
    } else if (key == "ads_scope_ready_trigger") {
        config.ads_scope_ready_trigger =
            parse_float_value(value);
    } else if (key == "ads_snap_window_ms") {
        config.ads_snap_window_ms = parse_int_value(value);
    } else if (key == "ads_snap_max_ai_force") {
        config.ads_snap_max_ai_force = parse_float_value(value);
    } else if (key == "ads_snap_max_ai_force_y") {
        config.ads_snap_max_ai_force_y = parse_float_value(value);
    } else if (key == "ads_completion_radius_px") {
        config.ads_completion_radius_px =
            parse_float_value(value);
    } else if (key == "ads_completion_fresh_frames") {
        config.ads_completion_fresh_frames =
            parse_int_value(value);
    } else if (key == "ads_target_wait_ms") {
        config.ads_target_wait_ms =
            parse_float_value(value);
    } else if (
        key == "ads_extension_budget_ms" ||
        key == "ads_max_acquisition_ms") {
        config.ads_extension_budget_ms =
            parse_float_value(value);
    } else if (key == "auto_fire_ready_error_px") {
        config.auto_fire_ready_error_px = parse_float_value(value);
    } else if (key == "auto_fire_ready_frames") {
        config.auto_fire_ready_frames = parse_int_value(value);
    } else if (key == "auto_fire_ready_max_ai_stick") {
        config.auto_fire_ready_max_ai_stick =
            parse_float_value(value);
    } else if (key == "cue_hold_body_lock_force_scale") {
        config.cue_hold_body_lock_force_scale =
            parse_float_value(value);
    } else if (key == "cue_hold_full_force_min_target_height_ratio") {
        config.cue_hold_full_force_min_target_height_ratio =
            parse_float_value(value);
    } else if (key == "body_lock_max_ai_force") {
        config.body_lock_max_ai_force = parse_float_value(value);
    } else if (key == "body_lock_max_ai_force_y") {
        config.body_lock_max_ai_force_y =
            parse_float_value(value);
    } else if (key == "body_lock_box_tolerance_px") {
        config.body_lock_box_tolerance_px =
            parse_float_value(value);
    } else if (key == "body_lock_activation_box_px") {
        config.body_lock_activation_box_px =
            parse_float_value(value);
    } else if (key == "aim_response_effect_delay_ms") {
        config.aim_response_effect_delay_ms = parse_float_value(value);
    } else if (key == "aim_response_initial_scale") {
        config.aim_response_initial_scale = parse_float_value(value);
    } else if (key == "body_free_initial_scale") {
        config.body_free_initial_scale = parse_float_value(value);
    } else if (key == "body_vertical_initial_scale") {
        config.body_vertical_initial_scale = parse_float_value(value);
    } else if (key == "ads_free_initial_scale") {
        config.ads_free_initial_scale = parse_float_value(value);
    } else if (key == "ads_vertical_initial_scale") {
        config.ads_vertical_initial_scale = parse_float_value(value);
    } else if (key == "body_slow_initial_scale" || key == "ads_slow_initial_scale" || key == "aim_response_learning_enabled") {
        // Retired: old profile data is accepted but never used for control.
    } else if (key == "desired_point_traversal_ms") {
        config.desired_point_traversal_ms =
            parse_float_value(value);
    } else if (key == "desired_point_boundary_exit_ms") {
        config.desired_point_boundary_exit_ms =
            parse_float_value(value);
    } else if (key == "visual_authority_enabled") {
        config.visual_authority_enabled =
            parse_bool_value(value);
    }
}

void apply_gamepad_recoil_value(
    GamepadRecoilConfig& config,
    const std::string& key,
    const std::string& value) {
    if (key == "enabled") {
        config.enabled = parse_bool_value(value);
    } else if (key == "feedback_amount") {
        config.feedback_amount = parse_float_value(value);
    } else if (key == "feedback_min_amount") {
        config.feedback_min_amount = parse_float_value(value);
    } else if (key == "feedback_max_amount") {
        config.feedback_max_amount = parse_float_value(value);
    } else if (key == "hipfire_multiplier") {
        config.hipfire_multiplier = parse_float_value(value);
    }
}

void apply_recoil_environment_overrides(GamepadRecoilConfig& config) {
    if (const char* enabled = std::getenv("ENABLE_RECOIL_RUNTIME")) {
        if (enabled[0] != '\0') {
            config.enabled = parse_bool_value(enabled);
        }
    }
    if (const char* enabled = std::getenv("RECOIL_ENABLED")) {
        if (enabled[0] != '\0') {
            config.enabled = parse_bool_value(enabled);
        }
    }
}

void apply_gamepad_environment_overrides(GamepadRuntimeConfig& config) {
    if (const char* auto_detect = std::getenv("GAMEPAD_XINPUT_AUTO_DETECT")) {
        if (auto_detect[0] != '\0') {
            config.xinput_auto_detect = parse_bool_value(auto_detect);
        }
    }
    if (const char* user_index = std::getenv("GAMEPAD_XINPUT_USER_INDEX")) {
        if (user_index[0] != '\0') {
            config.xinput_user_index = parse_uint_value(user_index);
            config.xinput_auto_detect = false;
        }
    }
}

void apply_vision_environment_overrides(VisionRuntimeConfig& config) {
    if (const char* capture_fps = std::getenv("VISION_CAPTURE_FPS")) {
        if (capture_fps[0] != '\0') {
            config.capture_fps = parse_int_value(capture_fps);
        }
    }
    if (const char* enabled = std::getenv("VISION_GPU_SERVICE_ENABLED")) {
        if (enabled[0] != '\0') {
            config.gpu_service_enabled =
                parse_bool_value(enabled);
        }
    }
    // fusion channel env overrides
    if (const char* fusion_enabled = std::getenv("FUSION_ENABLED")) {
        if (fusion_enabled[0] != '\0') {
            config.fusion_enabled =
                parse_bool_value(fusion_enabled);
        }
    }
    if (const char* fusion_off = std::getenv("FUSION_FORCE_OFF")) {
        if (fusion_off[0] != '\0') {
            if (parse_bool_value(fusion_off)) {
                config.fusion_enabled = false;
            }
        }
    }
    if (const char* fusion_session = std::getenv("FUSION_SESSION")) {
        if (fusion_session[0] != '\0') {
            config.fusion_session = fusion_session;
        }
    }
    if (const char* fusion_show = std::getenv("FUSION_SHOW_ALL_DETECTIONS")) {
        if (fusion_show[0] != '\0') {
            config.fusion_show_all_detections =
                parse_bool_value(fusion_show);
        }
    }
}

void apply_telemetry_environment_overrides(RuntimeTelemetryConfig& config) {
    if (const char* enabled = std::getenv("RUNTIME_TELEMETRY_ENABLED")) {
        if (enabled[0] != '\0') {
            config.enabled = parse_bool_value(enabled);
        }
    }
    if (const char* directory = std::getenv("RUNTIME_TELEMETRY_DIRECTORY")) {
        if (directory[0] != '\0') config.directory = directory;
    }
}

void apply_value(
    RuntimeConfig& config,
    const std::string& section,
    const std::string& key,
    const std::string& value) {
#define NATIVE_EDITABLE_FLOAT(SECTION, KEY, MEMBER, NAME, DEFAULT, MIN, MAX, HOT, RETAIN) if (section == SECTION && key == KEY) { config.gamepad.MEMBER = parse_float_value(value); return; }
#include "editable_float_parameters.inc"
#undef NATIVE_EDITABLE_FLOAT
    if (section == "mouse") {
        if (key == "independent_response") {
            config.mouse.response.independent_response = parse_bool_value(value);
            return;
        }
        if (key == "log_directory") {
            config.mouse.log_directory = parse_string_value(value);
            if (config.mouse.log_directory.empty()) throw std::runtime_error("invalid mouse.log_directory");
            return;
        }
        if (key == "recoil_enabled" || key == "recoil_require_ads" || key == "log_enabled") {
            const auto text = trim(value);
            if (text != "true" && text != "false") throw std::runtime_error("invalid mouse." + key);
            const bool flag = text == "true";
            if (key == "recoil_enabled") config.mouse.recoil_enabled = flag;
            else if (key == "recoil_require_ads") config.mouse.recoil_require_ads = flag;
            else config.mouse.log_enabled = flag;
            return;
        }
        // Input ownership settings must not silently accept malformed values.
        std::size_t used = 0;
        const auto text = trim(value);
        float parsed = 0;
        try { parsed = std::stof(text, &used); }
        catch (const std::exception&) { throw std::runtime_error("invalid mouse." + key); }
        if (used != text.size() || !std::isfinite(parsed))
            throw std::runtime_error("invalid mouse." + key);
#define MOUSE_RESPONSE_FIELD(KEY, DEFAULT, MIN, MAX) if (key == #KEY) { config.mouse.response.KEY = parsed; return; }
#include "mouse_response_fields.inc"
#undef MOUSE_RESPONSE_FIELD
        if (key == "speed") config.mouse.speed = parsed;
        else if (key == "breakaway") config.mouse.breakaway = parsed;
        else if (key == "bodylock_deadzone") config.mouse.bodylock_deadzone = parsed;
        else if (key == "bodylock_range_px") config.mouse.bodylock_range_px = parsed;
        else if (key == "bodylock_accel_ms") config.mouse.bodylock_accel_ms = parsed;
        else if (key == "bodylock_decel_ms") config.mouse.bodylock_decel_ms = parsed;
        else if (key == "bodylock_point_tolerance_px") config.mouse.bodylock_point_tolerance_px = parsed;
        else if (key == "dpi") config.mouse.dpi = parsed;
        else if (key == "sensitivity") config.mouse.sensitivity = parsed;
        else if (key == "fov") config.mouse.fov = parsed;
        else if (key == "ads_multiplier") config.mouse.ads_multiplier = parsed;
        else if (key == "recoil_counts_per_second") config.mouse.recoil_counts_per_second = parsed;
        else if (key == "log_max_mb") {
            if (parsed < 1 || parsed > 65536 || std::floor(parsed) != parsed)
                throw std::runtime_error("invalid mouse.log_max_mb: integer 1..65536");
            config.mouse.log_max_mb = static_cast<unsigned int>(parsed);
        }
    } else if (section == "runtime.vision") {
        apply_runtime_vision_value(config.vision, key, value);
    } else if (section == "runtime.telemetry") {
        if (key == "enabled") {
            config.telemetry.enabled = parse_bool_value(value);
        } else if (key == "directory") {
            config.telemetry.directory = parse_string_value(value);
        } else if (key == "manual_controller_hz") {
            config.telemetry.manual_controller_hz = parse_int_value(value);
        } else if (key == "queue_capacity") {
            config.telemetry.queue_capacity = parse_uint_value(value);
        } else if (key == "rotate_size_mb") {
            config.telemetry.rotate_size_mb = parse_uint_value(value);
        } else if (key == "max_files") {
            config.telemetry.max_files = parse_uint_value(value);
        }
    } else if (section == "runtime.performance") {
        if (key == "enabled") {
            config.performance.enabled = parse_bool_value(value);
        } else if (key == "interval_ms") {
            config.performance.interval_ms = parse_uint_value(value);
        } else if (key == "directory") {
            config.performance.directory = parse_string_value(value);
        } else if (key == "stdout_enabled") {
            config.performance.stdout_enabled = parse_bool_value(value);
        }
    } else if (section == "runtime.scheduler") {
        if (key == "controller_tick_hz") {
            config.scheduler.controller_tick_hz =
                parse_int_value(value);
        } else if (key == "mode") {
            config.scheduler.mode = parse_string_value(value);
        } else if (key == "spin_tail_us") {
            config.scheduler.spin_tail_us = parse_uint_value(value);
        } else if (key == "efficiency_core_affinity") {
            config.scheduler.efficiency_core_affinity =
                parse_bool_value(value);
        } else if (key == "efficiency_core_count") {
            config.scheduler.efficiency_core_count = parse_uint_value(value);
        }
    } else if (section == "runtime.input") {
        if (key == "device_id") {
            config.gamepad.input_device_id = parse_string_value(value);
        } else if (key == "device_name") {
            config.gamepad.input_device_name = parse_string_value(value);
        } else if (key == "auto_detect") {
            config.gamepad.xinput_auto_detect = parse_bool_value(value);
        } else if (key == "controller_index") {
            config.gamepad.xinput_user_index = parse_uint_value(value);
        } else if (key == "rb_counts_as_aiming") {
            config.gamepad.rb_counts_as_aiming = parse_bool_value(value);
        }
    } else if (section == "gamepad.touch_sequence") {
        auto& sequence = config.gamepad.touch_sequence;
        if (key == "upper_repeat" || key == "lower_repeat") {
            (key == "upper_repeat" ? sequence.upper_repeat : sequence.lower_repeat) = parse_bool_value(value);
        } else if (key == "gap_ms") {
            sequence.gap_ms = parse_int_value(value);
            if (sequence.gap_ms < 1 || sequence.gap_ms > 5000)
                throw std::runtime_error("expected a gap of 1 to 5000 ms");
        } else {
            (key == "upper" ? sequence.upper : sequence.lower) = parse_button_sequence(parse_string_value(value));
        }
    } else if (section == "runtime.output") {
        if (key == "enabled") config.output.enabled = parse_bool_value(value);
        else if (key == "validation_mode") config.output.validation_mode = parse_string_value(value);
    } else if (section == "gamepad.tracker") {
        if (key == "aim_height_ratio") {
            config.gamepad.tracker.aim_height_ratio = parse_float_value(value);
        } else if (key == "max_observation_age_ms") {
            config.gamepad.tracker.max_observation_age_ms = parse_float_value(value);
        }
    } else if (section == "gamepad.output_transfer") {
        auto& transfer = config.gamepad.output_transfer;
        if (key == "enabled") transfer.enabled = parse_bool_value(value);
        else if (key == "axial") transfer.axial = parse_bool_value(value);
        else if (key == "deadzone") transfer.deadzone = parse_float_value(value);
        else if (key == "outer_deadzone") transfer.outer_deadzone = parse_float_value(value);
        else if (key == "game_exponent") transfer.game_exponent = parse_float_value(value);
        else if (key == "input_start" || key == "input_end" || key == "output_start" || key == "output_end")
            apply_gamepad_aim_response_curve_value(transfer.curve, key, value);
        else if (key == "custom_points") {
            if (parse_string_value(value).empty()) transfer.curve.custom_count = 0;
            else apply_gamepad_aim_response_curve_value(transfer.curve, key, value);
        } else if (key == "curve_name") config.gamepad.output_curve_name = parse_string_value(value);
        else if (key == "response_model") {
            const auto name = parse_string_value(value);
            if (name == "power") transfer.response_model = GameStickResponseModel::Power;
            else if (name == "cod_linear_legacy_lut") transfer.response_model = GameStickResponseModel::CodLinearLegacyLut;
            else if (name == "custom_lut") transfer.response_model = GameStickResponseModel::CustomLut;
            else if (name == "output_lut") transfer.response_model = GameStickResponseModel::OutputLut;
            else throw std::runtime_error("expected power|cod_linear_legacy_lut|custom_lut|output_lut");
        }
    } else if (section == "gamepad.aim_response_curve") {
        apply_gamepad_aim_response_curve_value(
            config.gamepad.aim_response_curve, key, value);
    } else if (section == "gamepad" || section == "runtime.gamepad") {
        apply_runtime_gamepad_value(config.gamepad, key, value);
    } else if (section == "gamepad.ads") {
        auto& ads = config.gamepad.ai_aim;
        if (key == "strength_scale") {
            const float scale = parse_float_value(value);
            config.ads.strength_scale = scale;
            ads.ads_snap_max_ai_force *= scale;
        } else if (key == "vertical_strength_scale") {
            const float scale = parse_float_value(value);
            config.ads.vertical_strength_scale = scale;
            ads.ads_snap_max_ai_force_y *= scale;
        } else if (key == "activation_radius_px") {
            ads.ads_activation_radius_px =
                parse_float_value(value);
        } else if (key == "pickup_base_radius_px") {
            ads.ads_pickup_base_radius_px =
                parse_float_value(value);
        } else if (key == "scope_ready_trigger") {
            ads.ads_scope_ready_trigger =
                parse_float_value(value);
        } else if (key == "snap_duration_ms") {
            ads.ads_snap_window_ms = parse_int_value(value);
        } else if (key == "completion_radius_px") {
            ads.ads_completion_radius_px = parse_float_value(value);
            config.ads.completion_radius_px = ads.ads_completion_radius_px;
        } else if (key == "completion_fresh_frames") {
            ads.ads_completion_fresh_frames = parse_int_value(value);
            config.ads.completion_fresh_frames = ads.ads_completion_fresh_frames;
        } else if (key == "target_wait_ms") {
            ads.ads_target_wait_ms = parse_float_value(value);
            config.ads.target_wait_ms = ads.ads_target_wait_ms;
        } else if (
            key == "extension_budget_ms" ||
            key == "max_acquisition_ms") {
            ads.ads_extension_budget_ms = parse_float_value(value);
            config.ads.extension_budget_ms = ads.ads_extension_budget_ms;
        }
    } else if (section == "gamepad.bodylock") {
        auto& body = config.gamepad.ai_aim;
        if (key == "strength") {
            body.body_lock_max_ai_force = parse_float_value(value);
        } else if (key == "vertical_strength") {
            body.body_lock_max_ai_force_y = parse_float_value(value);
        } else if (key == "activation_range_px") {
            body.body_lock_activation_box_px = parse_float_value(value);
        } else if (key == "tolerance_px") {
            body.body_lock_box_tolerance_px = parse_float_value(value);
        }
    } else if (section == "gamepad.detection_haptics") {
        if (key == "enabled") {
            const auto text = trim(value);
            if (text != "true" && text != "false")
                throw std::runtime_error("gamepad.detection_haptics.enabled requires true or false");
            config.gamepad.detection_haptics.enabled = text == "true";
        }
    } else if (section == "gamepad.enemy_mark") {
        if (key == "enabled") {
            config.gamepad.enemy_mark.enabled =
                parse_bool_value(value);
        } else if (key == "l3_cooldown_ms") {
            config.gamepad.enemy_mark.l3_cooldown_ms = parse_uint_value(value);
        } else if (key == "lt_cooldown_ms") {
            config.gamepad.enemy_mark.lt_cooldown_ms = parse_uint_value(value);
        }
    } else if (section == "gamepad.auto_fire") {
        apply_gamepad_auto_fire_value(config.gamepad.auto_fire, key, value);
    } else if (section == "gamepad.ai_aim") {
        apply_gamepad_ai_aim_value(config.gamepad.ai_aim, key, value);
    } else if (section == "gamepad.recoil") {
        apply_gamepad_recoil_value(config.gamepad.recoil, key, value);
    }
}

void mark_environment_sources(RuntimeConfig& config) {
    auto mark = [&config](const char* environment, const char* key) {
        const char* value = std::getenv(environment);
        if (value != nullptr && value[0] != '\0') config.effective_sources[key] = "environment";
    };
    mark("VISION_CAPTURE_FPS", "runtime.vision.capture_fps");
    mark("VISION_GPU_SERVICE_ENABLED", "runtime.vision.gpu_service_enabled");
    mark("RUNTIME_TELEMETRY_ENABLED", "runtime.telemetry.enabled");
    mark("RUNTIME_TELEMETRY_DIRECTORY", "runtime.telemetry.directory");
    mark("GAMEPAD_XINPUT_AUTO_DETECT", "runtime.gamepad.xinput_auto_detect");
    mark("GAMEPAD_XINPUT_USER_INDEX", "runtime.gamepad.xinput_user_index");
    mark("ENABLE_RECOIL_RUNTIME", "gamepad.recoil.enabled");
    mark("RECOIL_ENABLED", "gamepad.recoil.enabled");
}

void validate_runtime_config(RuntimeConfig& config) {
    if (!std::isfinite(config.vision.cue_pickup_offset_y_px) ||
        config.vision.cue_pickup_offset_y_px < 10 || config.vision.cue_pickup_offset_y_px > 512)
        throw std::runtime_error("cue_pickup_offset_y_px must be within 10..512 pixels");
    auto invalid = [](const std::string& key, const std::string& range) {
        throw std::runtime_error(
            "invalid user override for " + key + "; accepted range: " + range);
    };
    auto& aim = config.gamepad.ai_aim;
    // Resolve at the config boundary, after game/environment inheritance. An
    // explicit canonical value always wins; explicit zero must fail validation.
    if (!config.effective_values.count("gamepad.bodylock.feedback_distance_px")) {
        if (!std::isfinite(aim.body_lock_box_tolerance_px) ||
            aim.body_lock_box_tolerance_px < 0 || aim.body_lock_box_tolerance_px > 2000)
            invalid("gamepad.bodylock.tolerance_px", "finite 0..2000 (legacy)");
        const bool has_legacy = config.effective_values.count("gamepad.bodylock.tolerance_px") ||
            config.effective_values.count("gamepad.ai_aim.body_lock_box_tolerance_px");
        aim.body_lock_feedback_distance_px = has_legacy
            ? legacy_bodylock_feedback_distance(aim.body_lock_box_tolerance_px) : kBodylockFeedbackDistancePx;
        for (const auto* legacy : {"gamepad.bodylock.tolerance_px", "gamepad.ai_aim.body_lock_box_tolerance_px"})
            if (config.effective_values.count(legacy))
                config.effective_sources["gamepad.bodylock.feedback_distance_px"] =
                    config.effective_source(legacy) + " (legacy conversion)";
    }
    // Translate historical tuning once. Canonical fields never inherit a
    // multiplier or recompute response time when an output limit changes.
    const auto resolve = [&](const char* path, float& value, float legacy) {
        if (!config.effective_values.count(path)) value = legacy;
    };
    resolve("gamepad.ads.output_limit_x", aim.ads_output_limit_x,
        std::clamp(aim.ads_snap_max_ai_force * kAdsVectorForceHeadroom, 0.f, 1.f));
    resolve("gamepad.ads.output_limit_y", aim.ads_output_limit_y,
        std::clamp(aim.ads_snap_max_ai_force_y * kAdsVectorForceHeadroom, 0.f, 1.f));
    resolve("gamepad.ads.response_time_ms", aim.ads_response_time_ms,
        std::clamp(static_cast<float>(aim.ads_snap_window_ms), 60.f, 350.f));
    resolve("gamepad.bodylock.output_limit_x", aim.bodylock_output_limit_x,
        std::clamp(aim.body_lock_max_ai_force, 0.f, 1.f));
    resolve("gamepad.bodylock.output_limit_y", aim.bodylock_output_limit_y,
        std::clamp(aim.body_lock_max_ai_force_y, 0.f, 1.f));
    const bool legacy_body = config.effective_values.count("gamepad.bodylock.strength") ||
        config.effective_values.count("gamepad.bodylock.vertical_strength") ||
        config.effective_values.count("gamepad.bodylock.feedback_distance_px") ||
        config.effective_values.count("gamepad.bodylock.tolerance_px") ||
        config.effective_values.count("gamepad.ai_aim.body_lock_max_ai_force") ||
        config.effective_values.count("gamepad.ai_aim.body_lock_max_ai_force_y") ||
        config.effective_values.count("gamepad.ai_aim.body_lock_box_tolerance_px");
    if (legacy_body) {
        resolve("gamepad.bodylock.response_time_x_ms", aim.bodylock_response_time_x_ms,
            std::clamp(1000.f * aim.body_lock_feedback_distance_px /
                std::max(1.f, aim.body_lock_max_ai_force * aim.adapter_response_px_per_second), 5.f, 1000.f));
        resolve("gamepad.bodylock.response_time_y_ms", aim.bodylock_response_time_y_ms,
            std::clamp(1000.f * aim.body_lock_feedback_distance_px /
                std::max(1.f, aim.body_lock_max_ai_force_y * aim.adapter_response_px_per_second), 5.f, 1000.f));
    }
    resolve("gamepad.assist.arrival_radius_px", aim.arrival_radius_px,
        config.effective_values.count("gamepad.ads.completion_radius_px") || config.effective_values.count("gamepad.ai_aim.ads_completion_radius_px")
            ? aim.ads_completion_radius_px : kArrivalRadiusPx);
    if (config.effective_values.count("gamepad.assist.minimum_position_stick")) {
        resolve("gamepad.ads.minimum_position_stick", aim.ads_minimum_position_stick, aim.minimum_position_stick);
        resolve("gamepad.bodylock.minimum_position_stick", aim.bodylock_minimum_position_stick, aim.minimum_position_stick);
    }
    if (config.effective_values.count("gamepad.assist.arrival_radius_px") ||
        config.effective_values.count("gamepad.ads.completion_radius_px") ||
        config.effective_values.count("gamepad.ai_aim.ads_completion_radius_px")) {
        resolve("gamepad.ads.arrival_radius_px", aim.ads_arrival_radius_px, aim.arrival_radius_px);
        resolve("gamepad.bodylock.arrival_radius_px", aim.bodylock_arrival_radius_px, aim.arrival_radius_px);
    }
    aim.normalized_assist_parameters = true;
    resolve("gamepad.assist.hipfire_ratio", aim.hipfire_ratio,
        std::clamp(aim.hipfire_multiplier, 0.f, 1.f));
    resolve("gamepad.recoil.output_amount", config.gamepad.recoil.output_amount,
        config.gamepad.recoil.feedback_amount);
    const auto& transfer = config.gamepad.output_transfer;
#define NATIVE_EDITABLE_FLOAT(SECTION, KEY, MEMBER, NAME, DEFAULT, MIN, MAX, HOT, RETAIN) if (!std::isfinite(config.gamepad.MEMBER) || config.gamepad.MEMBER < MIN || config.gamepad.MEMBER > MAX) invalid(SECTION "." KEY, "finite " + std::to_string(MIN) + ".." + std::to_string(MAX));
#include "editable_float_parameters.inc"
#undef NATIVE_EDITABLE_FLOAT
#define NATIVE_PARAMETER_RELATION(PATH, LEFT, OP, RIGHT) if (!(config.gamepad.LEFT OP config.gamepad.RIGHT)) invalid(PATH, "parameter relationship " #LEFT " " #OP " " #RIGHT);
#include "editable_parameter_relations.inc"
#undef NATIVE_PARAMETER_RELATION
    if (config.gamepad.auto_fire.fire_output != "RT" && config.gamepad.auto_fire.fire_output != "RB")
        invalid("gamepad.auto_fire.fire_output", "RT or RB");
    if (config.gamepad.auto_fire.manual_fire_input != "both" && config.gamepad.auto_fire.manual_fire_input != "RT" && config.gamepad.auto_fire.manual_fire_input != "RB")
        invalid("gamepad.auto_fire.manual_fire_input", "both, RT or RB");
    if (!std::isfinite(transfer.deadzone) || transfer.deadzone < 0.0f || transfer.deadzone > 0.5f)
        invalid("gamepad.output_transfer.deadzone", "finite 0..0.5");
    if (!std::isfinite(transfer.outer_deadzone) || transfer.outer_deadzone < 0.0f || transfer.outer_deadzone > 0.5f)
        invalid("gamepad.output_transfer.outer_deadzone", "finite 0..0.5");
    if (transfer.deadzone + transfer.outer_deadzone >= 1.0f)
        invalid("gamepad.output_transfer.outer_deadzone", "start + end deadzone must be less than 1");
    if (!std::isfinite(transfer.game_exponent) || transfer.game_exponent < 1.0f || transfer.game_exponent > 3.0f)
        invalid("gamepad.output_transfer.game_exponent", "finite 1..3");
    if (!std::isfinite(config.gamepad.recoil.hipfire_multiplier) ||
        config.gamepad.recoil.hipfire_multiplier < 0.0f ||
        config.gamepad.recoil.hipfire_multiplier > 1.0f)
        invalid("gamepad.recoil.hipfire_multiplier", "finite 0..1");
    if (!std::isfinite(config.gamepad.ai_aim.hipfire_multiplier) ||
        config.gamepad.ai_aim.hipfire_multiplier < 0.0f || config.gamepad.ai_aim.hipfire_multiplier > 3.0f)
        invalid("gamepad.ai_aim.hipfire_multiplier", "finite 0..3");
    const float initial_response = config.gamepad.ai_aim.aim_response_initial_scale;
    if (!std::isfinite(initial_response) ||
        (initial_response != 0.0f && initial_response < 80.0f))
        invalid("gamepad.ai_aim.aim_response_initial_scale", "0 inherits calibration; otherwise finite >=80");
    for (const auto& prior : {
            std::make_pair("body_vertical_initial_scale", config.gamepad.ai_aim.body_vertical_initial_scale),
            std::make_pair("body_free_initial_scale", config.gamepad.ai_aim.body_free_initial_scale),
            std::make_pair("ads_vertical_initial_scale", config.gamepad.ai_aim.ads_vertical_initial_scale),
            std::make_pair("ads_free_initial_scale", config.gamepad.ai_aim.ads_free_initial_scale)}) {
        if (!std::isfinite(prior.second) ||
            (prior.second != 0.0f && prior.second < 80.0f))
            invalid(std::string("gamepad.ai_aim.") + prior.first, "0 inherits legacy policy; otherwise finite >=80");
    }
    if (!config.mouse.response.valid())
        invalid("mouse", "invalid response limits, timing, geometry or acquisition radius");
    if (!std::isfinite(config.mouse.speed) || config.mouse.speed < 0.5f || config.mouse.speed > 3.0f)
        invalid("mouse.speed", "0.5..3");
    if (!std::isfinite(config.mouse.breakaway) || config.mouse.breakaway < 1.0f ||
        config.mouse.breakaway > 8.0f || config.mouse.breakaway < config.mouse.speed)
        invalid("mouse.breakaway", "1..8 and >= mouse.speed");
    if (!std::isfinite(config.mouse.bodylock_deadzone) || config.mouse.bodylock_deadzone < 0.0f ||
        config.mouse.bodylock_deadzone > 0.9f)
        invalid("mouse.bodylock_deadzone", "0..0.9");
    if (!std::isfinite(config.mouse.dpi) || config.mouse.dpi <= 0)
        invalid("mouse.dpi", "finite and > 0");
    if (config.mouse.bodylock_range_px != 0 &&
        (config.mouse.bodylock_range_px < 16 || config.mouse.bodylock_range_px > 2048))
        invalid("mouse.bodylock_range_px", "0 inherits shared range; otherwise 16..2048 pixels");
    if (config.mouse.bodylock_accel_ms != 0 &&
        (config.mouse.bodylock_accel_ms < 1 || config.mouse.bodylock_accel_ms > 250))
        invalid("mouse.bodylock_accel_ms", "0 uses shared rate; otherwise 1..250 ms");
    if (config.mouse.bodylock_decel_ms != 0 &&
        (config.mouse.bodylock_decel_ms < 1 || config.mouse.bodylock_decel_ms > 250))
        invalid("mouse.bodylock_decel_ms", "0 uses shared rate; otherwise 1..250 ms");
    if (config.mouse.bodylock_point_tolerance_px < 0 || config.mouse.bodylock_point_tolerance_px > 16)
        invalid("mouse.bodylock_point_tolerance_px", "0 retains shared policy; otherwise >0..16 pixels per axis");
    if (config.mouse.recoil_counts_per_second < 0 || config.mouse.recoil_counts_per_second > 10000)
        invalid("mouse.recoil_counts_per_second", "0..10000 counts/second, positive Y is down");
    if (!std::isfinite(config.mouse.sensitivity) || config.mouse.sensitivity <= 0)
        invalid("mouse.sensitivity", "finite and > 0");
    if (!std::isfinite(config.mouse.fov) || config.mouse.fov <= 0 || config.mouse.fov >= 180)
        invalid("mouse.fov", "0 < horizontal FOV < 180 degrees");
    if (!std::isfinite(config.mouse.ads_multiplier) || config.mouse.ads_multiplier <= 0)
        invalid("mouse.ads_multiplier", "finite and > 0");
    if (config.vision.capture_fps < 1 || config.vision.capture_fps > 1000)
        invalid("runtime.vision.capture_fps", "1..1000");
    if (config.vision.capture_width < 32 || config.vision.capture_width > 8192)
        invalid("runtime.vision.capture_width", "32..8192");
    if (config.vision.capture_height < 32 || config.vision.capture_height > 8192)
        invalid("runtime.vision.capture_height", "32..8192");
    if (config.vision.tensor_width < 32 || config.vision.tensor_width > 8192)
        invalid("runtime.vision.tensor_width", "32..8192");
    if (config.vision.tensor_height < 32 || config.vision.tensor_height > 8192)
        invalid("runtime.vision.tensor_height", "32..8192");
    if (config.vision.dynamic_viewport_enabled) {
        const auto valid_dimension = [](int value) {
            return value >= 32 && value <= 8192;
        };
        if (!valid_dimension(config.vision.viewport_precision_width) ||
            !valid_dimension(config.vision.viewport_precision_height) ||
            !valid_dimension(config.vision.viewport_normal_width) ||
            !valid_dimension(config.vision.viewport_normal_height) ||
            !valid_dimension(config.vision.viewport_rescue_width) ||
            !valid_dimension(config.vision.viewport_rescue_height)) {
            invalid("runtime.vision.viewport_*", "32..8192");
        }
        if (config.vision.viewport_precision_width >
                config.vision.viewport_normal_width ||
            config.vision.viewport_precision_height >
                config.vision.viewport_normal_height ||
            config.vision.viewport_normal_width >
                config.vision.viewport_rescue_width ||
            config.vision.viewport_normal_height >
                config.vision.viewport_rescue_height) {
            invalid(
                "runtime.vision.viewport_*",
                "precision <= normal <= rescue");
        }
        if (config.vision.viewport_rescue_width >
                config.vision.capture_width ||
            config.vision.viewport_rescue_height >
                config.vision.capture_height) {
            invalid(
                "runtime.vision.viewport_rescue_*",
                "rescue viewport must fit inside capture");
        }
        const auto matches_tensor_aspect =
            [&config](int width, int height) {
                return static_cast<long long>(width) *
                        config.vision.tensor_height ==
                    static_cast<long long>(height) *
                        config.vision.tensor_width;
            };
        if (!matches_tensor_aspect(
                 config.vision.viewport_precision_width,
                 config.vision.viewport_precision_height) ||
             !matches_tensor_aspect(
                 config.vision.viewport_normal_width,
                 config.vision.viewport_normal_height) ||
             !matches_tensor_aspect(
                 config.vision.viewport_rescue_width,
                 config.vision.viewport_rescue_height)) {
            invalid(
                "runtime.vision.viewport_*",
                "each viewport must match tensor aspect ratio");
        }
        if (config.vision.viewport_prediction_ms < 0.0f ||
            config.vision.viewport_prediction_ms > 500.0f) {
            invalid("runtime.vision.viewport_prediction_ms", "0..500");
        }
    }
    if (config.vision.idle_capture_fps < 1 || config.vision.idle_capture_fps > 240)
        invalid("runtime.vision.idle_capture_fps", "1..240");
    if (config.vision.aim_release_hold_ms < 0 || config.vision.aim_release_hold_ms > 5000)
        invalid("runtime.vision.aim_release_hold_ms", "0..5000");
    try {
        (void)pipeline_contract::MarkerPalette::from_hex(config.vision.enemy_marker_color, config.vision.friendly_marker_color);
    } catch (const std::invalid_argument& error) {
        invalid("runtime.vision.*_marker_color", error.what());
    }
    if (!std::isfinite(config.vision.target_height_ratio) ||
        config.vision.target_height_ratio < 0.01f || config.vision.target_height_ratio > 0.99f)
        invalid("runtime.vision.target_height_ratio", "0.01..0.99");
    if (!std::isfinite(config.vision.target_wide_low_height_ratio) ||
        config.vision.target_wide_low_height_ratio < 0.01f || config.vision.target_wide_low_height_ratio > 0.99f)
        invalid("runtime.vision.target_wide_low_height_ratio", "0.01..0.99");
    if (config.vision.color_readback_mode != "pageable" && config.vision.color_readback_mode != "pinned")
        invalid("runtime.vision.color_readback_mode", "pageable|pinned");
    if (config.telemetry.manual_controller_hz < 1 || config.telemetry.manual_controller_hz > 1000)
        invalid("runtime.telemetry.manual_controller_hz", "1..1000");
    if (config.telemetry.directory.empty())
        invalid("runtime.telemetry.directory", "non-empty path");
    if (config.performance.interval_ms < 1000 || config.performance.interval_ms > 60000)
        invalid("runtime.performance.interval_ms", "1000..60000");
    if (config.performance.directory.empty())
        invalid("runtime.performance.directory", "non-empty path");
    if (config.scheduler.controller_tick_hz < 100 || config.scheduler.controller_tick_hz > 2000)
        invalid("runtime.scheduler.controller_tick_hz", "100..2000");
    if (config.scheduler.mode != "legacy" && config.scheduler.mode != "precision")
        invalid("runtime.scheduler.mode", "legacy|precision");
    if (config.scheduler.spin_tail_us > 1000)
        invalid("runtime.scheduler.spin_tail_us", "0..1000");
    if (config.output.validation_mode != "strict")
        invalid("runtime.output.validation_mode", "strict");
    if (config.ads.strength_scale < 0.0f || config.ads.strength_scale > 3.0f)
        invalid("gamepad.ads.strength_scale", "0..3");
    if (config.ads.vertical_strength_scale < 0.0f || config.ads.vertical_strength_scale > 3.0f)
        invalid("gamepad.ads.vertical_strength_scale", "0..3");
    if (config.ads.completion_radius_px < 1.0f || config.ads.completion_radius_px > 64.0f)
        invalid("gamepad.ads.completion_radius_px", "1..64");
    if (config.gamepad.ai_aim.body_lock_activation_box_px < config.gamepad.ai_aim.bodylock_arrival_radius_px)
        invalid("gamepad.bodylock.activation_range_px", ">= gamepad.bodylock.arrival_radius_px; no implicit floor");
    if (config.ads.completion_fresh_frames < 1 || config.ads.completion_fresh_frames > 20)
        invalid("gamepad.ads.completion_fresh_frames", "1..20");
    if (config.gamepad.ai_aim.ads_target_wait_ms < 50.0f ||
        config.gamepad.ai_aim.ads_target_wait_ms > 1000.0f)
        invalid("gamepad.ads.target_wait_ms", "50..1000");
    if (config.gamepad.ai_aim.ads_extension_budget_ms < 0.0f ||
        config.gamepad.ai_aim.ads_extension_budget_ms > 1000.0f)
        invalid("gamepad.ads.extension_budget_ms", "0..1000");
    if (config.gamepad.ai_aim.ads_activation_radius_px <= 0.0f ||
        config.gamepad.ai_aim.ads_activation_radius_px > 2000.0f)
        invalid("gamepad.ads.activation_radius_px", "0..2000");
    if (config.gamepad.ai_aim.desired_point_traversal_ms < 40.0f ||
        config.gamepad.ai_aim.desired_point_traversal_ms > 2000.0f)
        invalid("gamepad.ai_aim.desired_point_traversal_ms", "40..2000");
    if (config.gamepad.ai_aim.desired_point_boundary_exit_ms < 50.0f ||
        config.gamepad.ai_aim.desired_point_boundary_exit_ms > 2000.0f)
        invalid("gamepad.ai_aim.desired_point_boundary_exit_ms", "50..2000");
    if (config.gamepad.aim_response_curve.calibration_reference_stick < 0.05f ||
        config.gamepad.aim_response_curve.calibration_reference_stick > 1.0f)
        invalid(
            "gamepad.aim_response_curve.calibration_reference_stick",
            "0.05..1");
    const auto validate_curve = [&](const AimResponseCurveConfig& curve, bool required, const char* path) {
    for (const auto window : {std::pair<float,float>{curve.input_start, curve.input_end}, {curve.output_start, curve.output_end}})
        if (!std::isfinite(window.first) || !std::isfinite(window.second) || window.first < 0 || window.second < 0 || window.first + window.second >= 1)
            invalid(path, "finite curve window with nonnegative endpoints and sum < 1");
    if (curve_has_window(curve) && !required)
        invalid(path, "curve windows require custom_lut");
    if (required || curve.custom_count != 0) {
        if (curve.custom_count < 2 || curve.custom_count > curve.custom_stick.size() ||
            curve.custom_stick[0] != 0 || curve.custom_response[0] != 0 ||
            curve.custom_stick[curve.custom_count - 1] != 1 || curve.custom_response[curve.custom_count - 1] != 1)
            invalid(path, "2..128 points with (0,0) and (1,1) endpoints");
        for (std::size_t i = 0; i < curve.custom_count; ++i) {
            const float x = curve.custom_stick[i], y = curve.custom_response[i];
            if (!std::isfinite(x) || !std::isfinite(y) || x < 0 || x > 1 || y < 0 || y > 1 ||
                (i && (x <= curve.custom_stick[i - 1] || y <= curve.custom_response[i - 1])))
                invalid(path, "finite strictly increasing input and response");
        }
    }
    };
    validate_curve(config.gamepad.aim_response_curve, config.gamepad.aim_response_curve.algorithm == AimResponseCurveAlgorithm::CustomLut, "gamepad.aim_response_curve.custom_points");
    validate_curve(transfer.curve, transfer.response_model == GameStickResponseModel::CustomLut || transfer.response_model == GameStickResponseModel::OutputLut, "gamepad.output_transfer.custom_points");
    if (config.gamepad.xinput_user_index > 3)
        invalid("runtime.input.controller_index", "0..3");
    if (!std::isfinite(config.gamepad.tracker.max_observation_age_ms) ||
        config.gamepad.tracker.max_observation_age_ms < 1 || config.gamepad.tracker.max_observation_age_ms > 250)
        invalid("gamepad.tracker.max_observation_age_ms", "1..250");
    if (!std::isfinite(config.gamepad.tracker.aim_height_ratio) || config.gamepad.tracker.aim_height_ratio < 0.0f ||
        config.gamepad.tracker.aim_height_ratio > 1.0f)
        invalid("gamepad.tracker.aim_height_ratio", "0..1");
    if (config.gamepad.auto_fire.pulse_width_ms <= 0.0f ||
        config.gamepad.auto_fire.pulse_period_ms <= 0.0f ||
        config.gamepad.auto_fire.pulse_width_ms >
            config.gamepad.auto_fire.pulse_period_ms)
        invalid(
            "gamepad.auto_fire.pulse_width_ms",
            "0 < pulse_width_ms <= pulse_period_ms");
}

}  // namespace

RuntimeConfig load_runtime_config(
    const std::filesystem::path& path,
    const std::string& profile_override,
    const std::string& game_override) {
    RuntimeConfig config;
    const std::filesystem::path config_path = path.empty()
        ? std::filesystem::path("config.toml")
        : path;
    std::ifstream input(config_path);
    if (!input) {
        if (!game_override.empty() && game_override != "default")
            throw std::runtime_error("game configuration file not found: " + config_path.string());
        if (!profile_override.empty()) {
            apply_profile(config, profile_override);
            config.effective_sources["runtime.profile"] = "cli";
        }

        apply_vision_environment_overrides(config.vision);
        apply_recoil_environment_overrides(config.gamepad.recoil);
        apply_gamepad_environment_overrides(config.gamepad);
        mark_environment_sources(config);
        validate_runtime_config(config);
        return config;
    }

    struct Entry { std::string section; std::string key; std::string value; std::string source = "user"; };
    std::vector<Entry> entries;
    std::unordered_set<std::string> games;
    std::string section;
    std::string line;
    std::size_t line_number = 0;
    while (std::getline(input, line)) {
        ++line_number;
        if (line_number == 1 && line.compare(0, 3, "\xef\xbb\xbf") == 0) line.erase(0, 3);
        line = trim(strip_comment(line));
        if (line.empty()) {
            continue;
        }
        if (line.front() == '[') {
            if (line.back() != ']' || line.size() < 3)
                throw std::runtime_error("invalid config section at line " + std::to_string(line_number));
            section = trim(line.substr(1, line.size() - 2));
            if (section.empty()) throw std::runtime_error("empty config section");
            if (section.rfind("games.", 0) == 0) {
                const auto end = section.find('.', 6);
                games.insert(section.substr(6, end == std::string::npos ? end : end - 6));
            }
            continue;
        }

        const std::size_t equals = line.find('=');
        if (equals == std::string::npos) {
            throw std::runtime_error("missing '=' at config line " + std::to_string(line_number));
        }
        const std::string key = trim(line.substr(0, equals));
        const std::string value = trim(line.substr(equals + 1));
        if (key.empty() || value.empty())
            throw std::runtime_error("empty config key/value at line " + std::to_string(line_number));
        entries.push_back(Entry{section, key, value});
    }

    // Resolve keys before applying values: some setters derive gains by
    // multiplying them, so applying base and override separately is incorrect.
    for (const auto& entry : entries)
        if (entry.section == "runtime" && entry.key == "game")
            config.game = parse_string_value(entry.value);
    const auto declared_game = config.game;
    if (!game_override.empty()) config.game = game_override;
    if (config.game.empty() || config.game.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") != std::string::npos)
        throw std::runtime_error("invalid game name: " + config.game);
    const bool independent_game = games.empty() && declared_game != "default";
    if (independent_game && config.game != declared_game)
        throw std::runtime_error("independent profile game mismatch: " + declared_game + " / " + config.game);
    if (config.game != "default" && games.count(config.game) == 0 && !independent_game)
        throw std::runtime_error("game block not found: " + config.game);
    config.effective_sources["runtime.game"] = game_override.empty() ? "user" : "cli";
    std::vector<Entry> resolved;
    for (const auto& entry : entries)
        if (entry.section.rfind("games.", 0) != 0 && !(entry.section == "runtime" && entry.key == "game"))
            resolved.push_back(entry);
    const auto prefix = "games." + config.game + ".";
    std::unordered_set<std::string> overridden;
    for (auto entry : entries) {
        if (entry.section.rfind(prefix, 0) != 0) continue;
        entry.section.erase(0, prefix.size());
        const auto key = entry.section + "." + entry.key;
        if (!overridden.insert(key).second)
            throw std::runtime_error("duplicate game setting: " + prefix + key);
        resolved.erase(std::remove_if(resolved.begin(), resolved.end(), [&](const Entry& base) {
            return base.section == entry.section && base.key == entry.key;
        }), resolved.end());
        entry.source = "game:" + config.game;
        resolved.push_back(std::move(entry));
    }
    entries = std::move(resolved);
    for (const auto& entry : entries) {
        // Retired profile data is readable but is not effective configuration,
        // including for reload policy comparisons.
        if (entry.section == "gamepad.ai_aim" &&
            (entry.key == "body_slow_initial_scale" || entry.key == "ads_slow_initial_scale" ||
             entry.key == "aim_response_learning_enabled")) continue;
        config.effective_values[entry.section + "." + entry.key] = entry.value;
    }

    if (!profile_override.empty()) {
        apply_profile(config, profile_override);
        config.effective_sources["runtime.profile"] = "cli";
    } else {
        for (const Entry& entry : entries) {
            if (entry.section == "runtime" && entry.key == "profile") {
                apply_profile(config, parse_string_value(entry.value));
            }
        }
    }
    for (const Entry& entry : entries) {
        if (entry.section == "runtime" && entry.key == "profile") continue;
        if (!is_known_key(entry.section, entry.key)) {
            config.diagnostics.push_back(
                "unknown config key: " + entry.section + "." + entry.key);
            continue;
        }
        const std::string full_key = entry.section + "." + entry.key;
        try {
            apply_value(config, entry.section, entry.key, entry.value);
        } catch (const std::exception& error) {
            throw std::runtime_error("invalid config value for " + full_key + ": " + error.what());
        }
        config.effective_sources[full_key] = entry.source;
    }

    apply_vision_environment_overrides(config.vision);
    apply_telemetry_environment_overrides(config.telemetry);
    apply_recoil_environment_overrides(config.gamepad.recoil);
    apply_gamepad_environment_overrides(config.gamepad);
    mark_environment_sources(config);
    validate_runtime_config(config);
    return config;
}

RuntimeConfig load_runtime_config(const std::filesystem::path& path) {
    return load_runtime_config(path, std::string{});
}

RuntimeConfig load_runtime_config(const std::filesystem::path& path,
    const std::string& profile_override) {
    return load_runtime_config(path, profile_override, std::string{});
}

}  // namespace controller_native
