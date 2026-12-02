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
    "gamepad.ads.strength_scale", "gamepad.ads.vertical_strength_scale",
    "gamepad.ai_aim.hipfire_multiplier",
    "gamepad.ai_aim.aim_response_initial_scale",
    "gamepad.ai_aim.body_free_initial_scale",
    "gamepad.ai_aim.ads_free_initial_scale",
    "gamepad.recoil.enabled", "gamepad.recoil.feedback_amount", "gamepad.recoil.hipfire_multiplier",
    "gamepad.detection_haptics.enabled",
    "gamepad.auto_fire.fire_output", "gamepad.auto_fire.manual_fire_input",
    "gamepad.auto_fire.manual_fire_activates_ai_aim",
    "runtime.vision.friendly_filter_enabled", "runtime.vision.target_height_ratio",
    "runtime.vision.target_wide_low_height_ratio"};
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
        return key=="gamepad.bodylock.tolerance_px" ||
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

} // namespace

bool vision_policy_changed(const controller_native::RuntimeConfig& before,
                           const controller_native::RuntimeConfig& after) noexcept {
    return before.vision.friendly_filter_enabled != after.vision.friendly_filter_enabled ||
        before.vision.target_height_ratio != after.vision.target_height_ratio ||
        before.vision.target_wide_low_height_ratio != after.vision.target_wide_low_height_ratio;
}

bool haptics_only_reload(const controller_native::RuntimeConfig& before,
                         const controller_native::RuntimeConfig& after) {
    const auto changed = changed_keys(before, after);
    return !changed.empty() && std::all_of(changed.begin(), changed.end(), [](const std::string& key) {
        return key == "gamepad.detection_haptics.enabled" || key == "gamepad.detection_haptics.strength";
    });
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
        if (key.find("fire_output") != std::string::npos || key.find("manual_fire_input") != std::string::npos) continue;
        if (key.find("enabled") != std::string::npos || key.find("activates") != std::string::npos) {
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
        if (catalog_retains) continue;
        if (key != "gamepad.detection_haptics.enabled" &&
            key != "gamepad.ai_aim.aim_response_initial_scale" &&
            key != "gamepad.ai_aim.body_free_initial_scale" &&
            key != "gamepad.ai_aim.ads_free_initial_scale" &&
            key != "gamepad.ai_aim.hipfire_multiplier") return false;
    }
    return true;
}

} // namespace runtime_app
