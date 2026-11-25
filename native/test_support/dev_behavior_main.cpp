#include "test_support/native_test_registry.h"

void register_bodylock_target_motion_observer_tests(native_test::Registry&);
void register_ads_zoom_replay_tests(native_test::Registry&);
void register_target_state_reducers_tests(native_test::Registry&);
void register_aim_dynamics_shaper_tests(native_test::Registry&);
void register_manual_stick_translation_tests(native_test::Registry&);
void register_response_model_aim_solver_tests(native_test::Registry&);
void register_bodylock_follow_controller_tests(native_test::Registry&);
void register_state_machine_replay_tests(native_test::Registry&);
void register_transfer_cooperation_tests(native_test::Registry&);

int main(int argc, char** argv) {
    native_test::Registry registry;
    register_ads_zoom_replay_tests(registry);
    register_target_state_reducers_tests(registry);
    register_bodylock_target_motion_observer_tests(registry);
    register_aim_dynamics_shaper_tests(registry);
    register_manual_stick_translation_tests(registry);
    register_response_model_aim_solver_tests(registry);
    register_bodylock_follow_controller_tests(registry);
    register_state_machine_replay_tests(registry);
    register_transfer_cooperation_tests(registry);
    return native_test::run(registry, argc, argv, "DevBehavior");
}
