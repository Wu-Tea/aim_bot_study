# Use the same controller library and selector implementation as the runtime.
function(cod_native_defaults target)
    target_include_directories(${target} PRIVATE ${PROJECT_SOURCE_DIR})
endfunction()
include(controller_native/controller_targets.cmake)
add_executable(dev_behavior_checks
    test_support/dev_behavior_main.cpp
    controller_native/bodylock_target_motion_observer_tests.cpp
    controller_native/aim_dynamics_shaper_tests.cpp
    controller_native/manual_stick_translation_tests.cpp
    controller_native/response_model_aim_solver_tests.cpp
    controller_native/bodylock_follow_controller_tests.cpp
    controller_native/state_machine_replay_tests.cpp
    controller_native/transfer_cooperation_tests.cpp
    runtime_app/vision_controller_adapter.cpp
    vision_native/src/target_selector.cpp
    vision_native/src/target_decision_policy.cpp
    vision_native/src/cue_identity.cpp
    vision_native/src/cue_acquisition_policy.cpp
    vision_native/src/target_selector_fusion.cpp)
target_compile_options(dev_behavior_checks PRIVATE /utf-8)
target_compile_definitions(dev_behavior_checks PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN VISION_BUILD_FAMILY_MODERN=1)
target_link_libraries(dev_behavior_checks PRIVATE controller_native_core winmm)
