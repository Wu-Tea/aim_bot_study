#pragma once

#include "aim_response_curve_plugin.h"
#include "game_stick_transfer.h"
#include "touch_sequence.h"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace controller_native {

#define NATIVE_EDITABLE_FLOAT(SECTION, KEY, MEMBER, NAME, DEFAULT, MIN, MAX, HOT, RETAIN) inline constexpr float k##NAME = DEFAULT;
#include "editable_float_parameters.inc"
#undef NATIVE_EDITABLE_FLOAT

struct VisionRuntimeConfig {
    bool enabled = true;
    int capture_width = 640;
    int capture_height = 512;
    int tensor_width = 480;
    int tensor_height = 384;
    bool require_isotropic_resize = true;
    bool friendly_filter_enabled = true;
    bool enemy_cue_enabled = true;
    std::string enemy_marker_color = "#FF00FF";
    std::string friendly_marker_color = "#00FFFF";
    float target_height_ratio = 0.40f;
    float target_wide_low_height_ratio = 0.65f;
    float cue_pickup_offset_y_px = 40.0f;
    bool dynamic_viewport_enabled = false;
    int viewport_precision_width = 320;
    int viewport_precision_height = 256;
    int viewport_normal_width = 480;
    int viewport_normal_height = 384;
    int viewport_rescue_width = 640;
    int viewport_rescue_height = 512;
    float viewport_prediction_ms = 100.0f;
    int capture_fps = 200;
    int idle_capture_fps = 60;
    bool keepwarm_when_idle = true;
    int aim_release_hold_ms = 0;
    std::string color_readback_mode = "pageable";
    std::string model_path = "models/archive/general/cod-body-20260604/best_480x384.engine";
    std::string fallback_model_path = "models/archive/general/cod-body-20260604/best.pt";
    // Compatibility-only config field. Native runtime termination is window-only.
    std::string quit_key;
    bool native_cue_sidecar = false;
    bool perf_log = false;
    bool gpu_service_enabled = true;
    // fusion visual overlay channel (disabled by default)
    bool fusion_enabled = false;
    std::string fusion_session = "dev";
    bool fusion_show_all_detections = false;
};

struct GamepadAiAimConfig {
    float manual_intent_begin = kManualIntentBegin;
    float manual_intent_full = kManualIntentFull;
    float ai_delta_gain = 1.0f;
    float hipfire_multiplier = 1.0f; // AI only; physical ADS-ready input is unscaled.
    float hipfire_ratio = kHipfireRatio;
    float ai_input_deadzone = kAiInputDeadzone;
    float minimum_position_stick = kMinimumPositionStick;
    float arrival_radius_px = kArrivalRadiusPx;
    float ads_minimum_position_stick = kAdsMinimumPositionStick;
    float ads_arrival_radius_px = kAdsArrivalRadiusPx;
    float bodylock_minimum_position_stick = kBodylockMinimumPositionStick;
    float bodylock_arrival_radius_px = kBodylockArrivalRadiusPx;
    float target_max_age_ms = 96.0f;
    // Response-demand normalization only; Vision owns target admission.
    float ads_activation_radius_px = 135.0f;
    // Small/far-target base pickup radius. Vision scales it smoothly with
    // apparent target height and applies it only to new selector identity.
    float ads_pickup_base_radius_px = kAdsPickupBaseRadiusPx;
    // Vision may start on a light LT press, but target-first ADS authority and
    // its acquisition clock begin only after the physical request is ready.
    float ads_activation_trigger = kAdsActivationTrigger;
    float ads_scope_ready_trigger = kAdsScopeReadyTrigger;
    int ads_snap_window_ms = 135;
    float ads_snap_max_ai_force = 1.0f;
    float ads_snap_max_ai_force_y = 1.0f;
    float ads_output_limit_x = kAdsOutputLimitX;
    float ads_output_limit_y = kAdsOutputLimitY;
    float ads_response_time_ms = kAdsResponseTimeMs;
    float bodylock_output_limit_x = kBodylockOutputLimitX;
    float bodylock_output_limit_y = kBodylockOutputLimitY;
    float bodylock_response_time_x_ms = kBodylockResponseTimeXMs;
    float bodylock_response_time_y_ms = kBodylockResponseTimeYMs;
    // Set after configuration resolution; programmatic device adapters keep
    // their own units and resolve through the adapter boundary.
    bool normalized_assist_parameters = false;
    float ads_completion_radius_px = 8.0f;
    int ads_completion_fresh_frames = 3;
    // Bounds the one-LT opportunity to receive the first selected target.
    float ads_target_wait_ms = 220.0f;
    // Extra completion budget after ads_snap_window_ms. Exhaustion removes
    // exclusive input ownership; it does not declare the target reached.
    float ads_extension_budget_ms = 220.0f;
    float auto_fire_ready_error_px = 16.0f;
    int auto_fire_ready_frames = 2;
    float auto_fire_ready_max_ai_stick = 6000.0f;
    float cue_hold_body_lock_force_scale = 0.35f;
    // A same-generation cue continuation retains full BodyLock authority once
    // the last direct body height reaches this capture-height ratio. Smaller
    // targets keep the conservative cue-hold scale; the transition is smooth.
    float cue_hold_full_force_min_target_height_ratio = 0.25f;
    float body_lock_max_ai_force = kBodylockStrength;
    float body_lock_max_ai_force_y = kBodylockVerticalStrength;
    float body_lock_box_tolerance_px = 18.0f; // Legacy input, converted once by the loader.
    // Zero denotes an unresolved legacy in-memory config; never a valid user value.
    float body_lock_feedback_distance_px = 0.0f;
    float body_lock_activation_box_px = kBodylockActivationRangePx;
    // End-to-end command-to-captured-motion delay used only by online plant
    // identification. It does not delay actuation or change control cadence.
    float aim_response_effect_delay_ms = 9.0f;
    // Gamepad-only response prior, in px/(effective stick*s). Zero inherits
    // the adapter calibration. Does not change the BodyLock feedback horizon.
    float aim_response_initial_scale = 0.0f;
    // Physical hipfire/ADS priors. Historical *_free keys stay readable; zero inherits calibration.
    float body_free_initial_scale = 0.0f;
    float body_vertical_initial_scale = 0.0f;
    float ads_free_initial_scale = 0.0f;
    float ads_vertical_initial_scale = 0.0f;
    // Device adapters with a calibrated linear response disable stick learning.
    // Native device-adapter units; ordinary gamepad configuration keeps 500.
    float adapter_response_px_per_second = 500.0f;
    float adapter_ads_speed = 1.0f;
    float adapter_force_budget_scale = 1.0f;
    float adapter_bodylock_manual_weight = 1.0f;
    bool adapter_direct_mouse_manual = false;
    bool adapter_independent_mouse_response = false;
    float adapter_bodylock_deadzone = 0.0f;
    float adapter_bodylock_accel_ms = 0.0f;
    float adapter_bodylock_decel_ms = 0.0f;
    float adapter_bodylock_point_tolerance_px = 0.0f;
    // Provisional V1 intent calibration. These values control how quickly a
    // sustained right-stick request can move D across the currently valid R,
    // and when continued pressure at R's boundary becomes an explicit exit.
    float desired_point_traversal_ms = 180.0f;
    float desired_point_boundary_exit_ms = 50.0f;
    // BodyLock-only rollout switch. ADS authority remains full after admission;
    // selector-owned enemy evidence bounds only continuing BodyLock authority.
    bool visual_authority_enabled = true;
};

struct GamepadRecoilConfig {
    bool enabled = true;
    bool selection_log_enabled = true;
    bool profile_despike_enabled = true;
    // Explicit opt-in is available only to offline profile/recognizer tools.
    // Runtime TOML/environment cannot enable either retired production path.
    bool profile_playback_enabled = false;
    bool native_recognizer_enabled = false;
    bool recognizer_log_enabled = false;
    std::string recognizer_game = "cod22";
    std::string profile_directory = "artifacts/recoil_profiles";
    std::string calibration_directory = "artifacts/recoil_calibration";
    std::string weapon_directory = "artifacts/recoil_app/weapons";
    std::string recognizer_state_path;
    int recognizer_fps = 5;
    float profile_amount = 1.0f;
    float profile_x_amount = 1.0f;
    float feedback_amount = 0.20f;
    float output_amount = -1.0f; // Unresolved legacy programmatic config.
    // Multiplies the bounded live recoil only while physical ADS is not ready.
    float hipfire_multiplier = 1.0f;
    // Target-independent live recoil boundary. No file-backed timeline is
    // consulted by the production reducer.
    float feedback_min_amount = 0.14f;
    float feedback_max_amount = 0.34f;
    float profile_lead_ms = 0.0f;
    float profile_velocity_reference_ms = 10.0f;
    float profile_despike_threshold_px = 2.0f;
    float profile_despike_ratio = 3.0f;
    float piecewise_mid_pixels_y = 45.0f;
    float piecewise_max_pixels_y = 180.0f;
    float piecewise_mid_ratio_y = 0.65f;
};

struct GamepadAutoFireConfig {
    bool enabled = true;
    std::string fire_output = "RB";
    std::string manual_fire_input = "both";
    bool manual_fire_activates_ai_aim = true;
    bool aim_only = true;
    float max_source_age_ms = 50.0f;
    bool require_aim_ready = true;
    // Suppresses synthetic fire from physical ADS press, independent of target
    // arrival/readiness; native passthrough and acquisition remain immediate.
    float ads_press_delay_ms = kAdsPressDelayMs;
    float manual_takeover_release_seconds = 0.035f;
    float manual_takeover_resume_delay_seconds = 0.085f;
    float pulse_width_ms = kFirePulseWidthMs;
    float pulse_period_ms = kFirePulsePeriodMs;
};

struct GamepadTrackerConfig {
    float aim_height_ratio = 0.365f;
    // Fresh detector measurements older than this are never admitted.
    float max_observation_age_ms = 50.0f;
};

struct GamepadEnemyMarkConfig {
    bool enabled = true;
    unsigned int l3_cooldown_ms = 1000;
    unsigned int lt_cooldown_ms = 1000;
};

struct GamepadDetectionHapticsConfig {
    bool enabled = false;
    float strength = kDetectionHapticsStrength;
};

struct GamepadRuntimeConfig {
    TouchSequenceConfig touch_sequence;
    std::string auto_fire_output = "RB";
    bool rb_counts_as_aiming = false;
    bool xinput_auto_detect = true;
    unsigned int xinput_user_index = 0;
    std::string input_device_id;
    std::string input_device_name;
    GamepadTrackerConfig tracker;
    GamepadEnemyMarkConfig enemy_mark;
    GamepadDetectionHapticsConfig detection_haptics;
    GamepadAutoFireConfig auto_fire;
    GamepadAiAimConfig ai_aim;
    AimResponseCurveConfig aim_response_curve;
    bool follow_response_curve = false;
    std::string output_curve_name;
    GameStickTransferConfig output_transfer;
    GamepadRecoilConfig recoil;
};

struct RuntimeTelemetryConfig {
    bool enabled = false;
    std::string directory = "runs/native_perf";
    int manual_controller_hz = 100;
    unsigned int queue_capacity = 8192;
    unsigned int rotate_size_mb = 256;
    unsigned int max_files = 10;
};

struct RuntimePerformanceConfig {
    bool enabled = false;
    unsigned int interval_ms = 5000;
    std::string directory = "runs/perf_summary";
    bool stdout_enabled = true;
};

struct RuntimeSchedulerConfig {
    int controller_tick_hz = 1000;
    std::string mode = "legacy";
    unsigned int spin_tail_us = 50;
    // Pin this process to efficiency cores (E-cores) when running on a hybrid
    // CPU (Intel 12th-gen+). Keeps the game's performance cores clear so the
    // vision/runtime load never competes with game threads. No-op on uniform
    // (non-hybrid) systems where no distinct E-core class is detected.
    bool efficiency_core_affinity = true;
    // Number of E-cores pinned to the runtime. The runtime is GPU-bound and its
    // CPU-side work (preprocess/schedule/poll) needs only a couple of cores;
    // every E-core beyond this stays available to the game.
    unsigned int efficiency_core_count = 3;
};

struct RuntimeOutputConfig {
    bool enabled = true;
    std::string validation_mode = "strict";
};

struct CompactAdsConfig {
    float strength_scale = 1.0f;
    float vertical_strength_scale = 1.0f;
    float completion_radius_px = 8.0f;
    int completion_fresh_frames = 3;
    float target_wait_ms = 220.0f;
    float extension_budget_ms = 220.0f;
};

struct MouseResponseSettings {
    bool independent_response = false;
#define MOUSE_RESPONSE_FIELD(KEY, DEFAULT, MIN, MAX) float KEY = static_cast<float>(DEFAULT);
#include "mouse_response_fields.inc"
#undef MOUSE_RESPONSE_FIELD
    bool valid() const noexcept {
#define MOUSE_RESPONSE_FIELD(KEY, DEFAULT, MIN, MAX) if (!(KEY >= static_cast<float>(MIN) && KEY <= static_cast<float>(MAX))) return false;
#include "mouse_response_fields.inc"
#undef MOUSE_RESPONSE_FIELD
        return ads_arrival_radius_px <= ads_pickup_radius_px;
    }
};

struct RuntimeMouseConfig {
    MouseResponseSettings response{};
    float speed = 2.0f;
    float breakaway = 4.0f;
    // Per-axis normalized physical rate, after counts/dt conversion. Mouse only.
    float bodylock_deadzone = 0.5f;
    float bodylock_range_px = 180.0f;
    float bodylock_accel_ms = 40.0f;
    float bodylock_decel_ms = 25.0f;
    float bodylock_point_tolerance_px = 3.0f;
    float dpi = 1200.0f;
    float sensitivity = 5.0f;
    float fov = 104.0f; // Horizontal FOV at 16:9, in degrees.
    float ads_multiplier = 1.0f;
    bool recoil_enabled = true;
    float recoil_counts_per_second = 30.0f;
    bool recoil_require_ads = true;
    bool log_enabled = true;
    std::string log_directory = "runs/mouse";
    unsigned int log_max_mb = 2048;
};

struct RuntimeConfig {
    std::string game = "default";
    std::string profile = "legacy";
    VisionRuntimeConfig vision;
    RuntimeTelemetryConfig telemetry;
    RuntimePerformanceConfig performance;
    RuntimeSchedulerConfig scheduler;
    RuntimeOutputConfig output;
    RuntimeMouseConfig mouse;
    CompactAdsConfig ads;
    GamepadRuntimeConfig gamepad;
    std::map<std::string, std::string> effective_sources;
    std::map<std::string, std::string> effective_values;
    std::vector<std::string> diagnostics;
    std::string build_commit = "unknown";
    // Hash of the actual module selected by the process. This is kept
    // separate from source/config provenance so a session can prove which
    // executable produced its telemetry without recording a filesystem path.
    std::uint32_t control_architecture_version = 0;
    std::uint32_t control_event_schema_version = 0;

    std::string effective_source(const std::string& key) const {
        const auto found = effective_sources.find(key);
        return found == effective_sources.end() ? "default" : found->second;
    }
};

RuntimeConfig load_runtime_config(const std::filesystem::path& path);
RuntimeConfig load_runtime_config(
    const std::filesystem::path& path,
    const std::string& profile_override);
RuntimeConfig load_runtime_config(
    const std::filesystem::path& path,
    const std::string& profile_override,
    const std::string& game_override);

}  // namespace controller_native
