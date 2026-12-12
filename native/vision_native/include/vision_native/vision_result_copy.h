#pragma once

#include "types.h"

namespace vision_native {

inline void copy_selector_identity_fields(
    VisionResult& destination,
    const VisionResult& source) noexcept {
    destination.selector_identity_protocol = source.selector_identity_protocol;
    destination.selector_target_generation = source.selector_target_generation;
    destination.selector_target_changed = source.selector_target_changed;
    destination.selector_range_transfer = source.selector_range_transfer;
    destination.directed_pickup_epoch = source.directed_pickup_epoch;
    destination.has_selected_detection = source.has_selected_detection;
    destination.selected_detection_index = source.selected_detection_index;
    destination.enemy_cue_current = source.enemy_cue_current;
    destination.enemy_identity_confirmed = source.enemy_identity_confirmed;
    destination.selection_diagnostics = source.selection_diagnostics;
}

}  // namespace vision_native
