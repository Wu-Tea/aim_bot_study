# Included from the native root: shares the current controller and Vision libraries.
add_library(mouse_native_control STATIC
    mouse_native/mouse_rate_adapter.cpp
    mouse_native/mouse_actuator_adapter.cpp
    mouse_native/mouse_sensitivity_calibrator.cpp
    mouse_native/mouse_controller_facade.cpp
    mouse_native/mouse_diagnostics.cpp
    mouse_native/mouse_controller_runtime_core.cpp
    mouse_native/mouse_relay_client.cpp
    mouse_native/mouse_controller_session.cpp
    mouse_native/mouse_emergency_exit.cpp
    mouse_native/mouse_win32_debug_transport.cpp
    mouse_native/mouse_interception_transport.cpp
    mouse_native/mouse_virtual_hid_transport.cpp
    mouse_native/mouse_runtime_supervisor.cpp
    mouse_link/fakerinput_output.cpp)
cod_native_defaults(mouse_native_control)
target_link_libraries(mouse_native_control PUBLIC controller_native_core setupapi user32 hid cfgmgr32)

add_executable(cod_native_mouse_runtime
    runtime_app/mouse_runtime_main.cpp
    runtime_app/runtime_timing.cpp
    runtime_app/vision_service.cpp
    runtime_app/vision_controller_adapter.cpp)
cod_native_defaults(cod_native_mouse_runtime)
target_link_libraries(cod_native_mouse_runtime PRIVATE
    mouse_native_control vision_native_core winmm windowsapp advapi32)

# Driver installation is separate. The runtime diagnoses missing dependencies.
set(Interception_DLL "${PROJECT_SOURCE_DIR}/../runtime_deps/windows-x64/interception.dll"
    CACHE FILEPATH "Optional x64 Interception runtime library")
if(EXISTS "${Interception_DLL}")
    add_custom_command(TARGET cod_native_mouse_runtime POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${Interception_DLL}"
            "$<TARGET_FILE_DIR:cod_native_mouse_runtime>/interception.dll"
        VERBATIM)
endif()
