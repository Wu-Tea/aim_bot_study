#pragma once

#include "controller_native/runtime_config.h"
#include "controller_native/sdl_gamepad_reader.h"

namespace runtime_app {

std::unique_ptr<controller_native::SdlGamepadReader> open_sdl_input_reader(
    const controller_native::GamepadRuntimeConfig& config, bool log_devices);
unsigned int select_xinput_user_index(
    const controller_native::GamepadRuntimeConfig& config, bool enabled, bool log_devices);

}  // namespace runtime_app
