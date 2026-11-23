#pragma once
#include "control_frame.h"
#include "manual_stick_translation.h"
#include "output_composer.h"
#include <stdexcept>

namespace controller_native {
inline const GamepadOutputState &compose_manual_output(const PhysicalGamepadState &sample, std::uint64_t sequence,
                                                       const GamepadRuntimeConfig &config,
                                                       OutputComposer &composer) {
    const auto physical = sample.connected ? sample : PhysicalGamepadState{};
    auto frame = ControlFrame::begin(physical, pipeline_contract::ControllerTickId::from(sequence),
                                     pipeline_contract::EventSequence::from(sequence));
    auto stick = translate_manual_stick({physical.right_x, physical.right_y}, config);
    frame.pre_recoil_command() =
        pipeline_contract::PreRecoilStickCommand::from_stick(stick, frame.sample_sequence());
    if (composer.compose(frame) != OutputComposeStatus::Ok)
        throw std::runtime_error("manual relay input is invalid");
    return *composer.finalized_output();
}
} // namespace controller_native
