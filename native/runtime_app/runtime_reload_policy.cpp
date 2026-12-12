#include "runtime_reload_policy.h"
#include "controller_native/bodylock_feedback_geometry.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>
#include <vector>

namespace runtime_app {
namespace {

const std::set<std::string> hot_keys = [] {
    std::set<std::string> result{
#include "additional_hot_parameters.inc"
    };
    // Catalog-owned floats take their eligibility only from the catalog.
#define NATIVE_EDITABLE_FLOAT(SECTION, KEY, MEMBER, NAME, DEFAULT, MIN, MAX, HOT, RETAIN) if (HOT) result.insert(SECTION "." KEY);
#include "editable_float_parameters.inc"
#undef NATIVE_EDITABLE_FLOAT
    return result;
}();

// Walk the sorted maps once, including additions and removals. Both restart
// eligibility and motion history retention use the same definition of a change.
std::vector<std::string> changed_keys(const controller_native::RuntimeConfig& before,
                                      const controller_native::RuntimeConfig& after) {
    std::vector<std::string> changed;
    auto a = before.effective_values.begin();
    auto b = after.effective_values.begin();
    while (a != before.effective_values.end() || b != after.effective_values.end()) {
        if (b == after.effective_values.end() ||
            (a != before.effective_values.end() && a->first < b->first)) {
            changed.push_back(a++->first);
        } else if (a == before.effective_values.end() || b->first < a->first) {
            changed.push_back(b++->first);
        } else {
            if (a->second != b->second) changed.push_back(a->first);
            ++a;
            ++b;
        }
    }
    // Persistence migration changes spelling, not control. Compare this
    // setting at its resolved owner so saving an old profile at the same
    // effective distance does not spuriously require a restart.
    const auto distance = [](const controller_native::RuntimeConfig& config) {
        return controller_native::bodylock_feedback_distance(
            config.gamepad.ai_aim.body_lock_box_tolerance_px,
            config.gamepad.ai_aim.body_lock_feedback_distance_px);
    };
    changed.erase(std::remove_if(changed.begin(), changed.end(), [](const std::string& key) {
        return key.rfind("mouse.", 0)==0 || key=="gamepad.bodylock.tolerance_px" ||
            key=="gamepad.ai_aim.body_lock_box_tolerance_px" ||
            key=="gamepad.bodylock.feedback_distance_px";
    }), changed.end());
    if (distance(before)!=distance(after)) changed.push_back("gamepad.bodylock.feedback_distance_px");
    const auto& old_sequence = before.gamepad.touch_sequence;
    const auto& new_sequence = after.gamepad.touch_sequence;
    changed.erase(std::remove_if(changed.begin(), changed.end(), [&](const std::string& key) {
        if (key == "gamepad.touch_sequence.upper") return old_sequence.upper == new_sequence.upper;
        if (key == "gamepad.touch_sequence.lower") return old_sequence.lower == new_sequence.lower;
        if (key == "gamepad.touch_sequence.upper_repeat") return old_sequence.upper_repeat == new_sequence.upper_repeat;
        if (key == "gamepad.touch_sequence.lower_repeat") return old_sequence.lower_repeat == new_sequence.lower_repeat;
        return key == "gamepad.touch_sequence.gap_ms" && old_sequence.gap_ms == new_sequence.gap_ms;
    }), changed.end());
    return changed;
}

bool independent_of_controller(const std::string& key) {
    return key == "runtime.vision.capture_fps" || key == "runtime.vision.idle_capture_fps" ||
        key == "gamepad.enemy_mark.enabled" || key.rfind("gamepad.touch_sequence.", 0) == 0 ||
        key.rfind("gamepad.detection_haptics.", 0) == 0;
}

} // namespace

bool vision_policy_changed(const controller_native::RuntimeConfig& before,
                           const controller_native::RuntimeConfig& after) noexcept {
    return before.vision.friendly_filter_enabled != after.vision.friendly_filter_enabled ||
        before.vision.enemy_cue_enabled != after.vision.enemy_cue_enabled ||
        before.vision.enemy_marker_color != after.vision.enemy_marker_color ||
        before.vision.friendly_marker_color != after.vision.friendly_marker_color ||
        before.vision.cue_pickup_offset_y_px != after.vision.cue_pickup_offset_y_px ||
        before.gamepad.ai_aim.ads_pickup_base_radius_px != after.gamepad.ai_aim.ads_pickup_base_radius_px ||
        before.vision.target_height_ratio != after.vision.target_height_ratio ||
        before.vision.target_wide_low_height_ratio != after.vision.target_wide_low_height_ratio;
}

ReloadTargets reload_targets(const controller_native::RuntimeConfig& before,
                             const controller_native::RuntimeConfig& after) {
    ReloadTargets targets;
    for (const auto& key : changed_keys(before, after)) {
        if (!independent_of_controller(key)) targets.controller = true;
        if (key.rfind("gamepad.touch_sequence.", 0) == 0 || key.rfind("gamepad.output_transfer.", 0) == 0 ||
            key.rfind("gamepad.aim_response_curve.", 0) == 0 || key == "gamepad.follow_response_curve")
            targets.relay = true;
    }
    return targets;
}

std::string hot_reload_restrictions(const controller_native::RuntimeConfig& before,
                                   const controller_native::RuntimeConfig& after) {
    if (!after.diagnostics.empty()) throw std::runtime_error(after.diagnostics.front());
    if (!before.vision.gpu_service_enabled && vision_policy_changed(before, after))
        return "vision policy requires GPU service or restart";

    // Keep strict boundary validation: the general loader still has legacy
    // fallback parsers. Validate even unchanged hot values before committing.
    for (const auto& entry : after.effective_values) {
        const auto& key = entry.first;
        const auto& value = entry.second;
        if (!hot_keys.count(key)) continue;
        // These have dedicated parsers and validation in load_runtime_config.
        static const std::set<std::string> text_keys{
            "gamepad.auto_fire.fire_output", "gamepad.auto_fire.manual_fire_input",
            "runtime.vision.enemy_marker_color", "runtime.vision.friendly_marker_color",
            "gamepad.touch_sequence.upper", "gamepad.touch_sequence.lower",
            "gamepad.output_transfer.curve_name", "gamepad.output_transfer.custom_points",
            "gamepad.output_transfer.response_model", "gamepad.aim_response_curve.custom_points",
            "gamepad.aim_response_curve.algorithm"};
        if (text_keys.count(key)) continue;
        if (key.find("enabled") != std::string::npos || key.find("activates") != std::string::npos ||
            key == "gamepad.output_transfer.axial" || key == "gamepad.follow_response_curve" ||
            key == "gamepad.touch_sequence.upper_repeat" || key == "gamepad.touch_sequence.lower_repeat") {
            if (value != "true" && value != "false") throw std::runtime_error("invalid boolean: " + key);
        } else {
            std::size_t used = 0;
            const float number = std::stof(value, &used);
            if (used != value.size() || !std::isfinite(number)) throw std::runtime_error("invalid number: " + key);
        }
    }
    std::string restart;
    for (const auto& key : changed_keys(before, after)) {
        if (!hot_keys.count(key)) restart += (restart.empty() ? "" : ", ") + key;
    }
    return restart;
}

bool preserve_motion_history_on_reload(const controller_native::RuntimeConfig& before,
                                          const controller_native::RuntimeConfig& after) {
    const auto changed = changed_keys(before, after);
    if (changed.empty()) return false;
    // These controls change actuation settings, not game response.
    for (const auto& key : changed) {
        bool catalog_retains = false;
#define NATIVE_EDITABLE_FLOAT(SECTION, KEY, MEMBER, NAME, DEFAULT, MIN, MAX, HOT, RETAIN) if (key == SECTION "." KEY) catalog_retains = RETAIN;
#include "editable_float_parameters.inc"
#undef NATIVE_EDITABLE_FLOAT
        if (catalog_retains || independent_of_controller(key)) continue;
        if (key != "gamepad.ai_aim.aim_response_initial_scale" &&
            key != "gamepad.ai_aim.body_free_initial_scale" &&
            key != "gamepad.ai_aim.body_vertical_initial_scale" &&
            key != "gamepad.ai_aim.ads_free_initial_scale" &&
            key != "gamepad.ai_aim.ads_vertical_initial_scale" &&
            key != "gamepad.ai_aim.hipfire_multiplier") return false;
    }
    return true;
}

} // namespace runtime_app
