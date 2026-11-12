#pragma once
#include "manual_relay.h"
#include "controller_native/native_gamepad_controller.h"

namespace runtime_app {
inline void apply_relay_deliveries(controller_native::NativeGamepadController& controller,
                                  const ManualRelay::Deliveries& deliveries) {
    if (deliveries.overflow) controller.invalidate_delivery_history();
    for (std::size_t i = 0; i < deliveries.count; ++i) {
        const auto& delivery = deliveries.values[i];
        const auto& actual = delivery.output;
        if (actual.reconnect_attempted) controller.invalidate_delivery_history();
        controller_native::GamepadOutputState output;
        output.right_x = actual.delivered_right_x;
        output.right_y = actual.delivered_right_y;
        controller.observe_delivered_output(output, actual.delivered,
            actual.submitted_at_seconds, delivery.manual);
    }
}
} // namespace runtime_app
