#include "touch_sequence.h"
#include "sdl_touchpad_state.h"
#include "incident_fixture_support.h"
#include <cmath>
#include <random>
#include "output_composer.h"
#include "test_support/native_test_registry.h"

#include <limits>
#include <stdexcept>

namespace {
using namespace controller_native;
void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
PhysicalGamepadState touching() {
    PhysicalGamepadState input;
    input.connected = true;
    input.touchpad_fingers[0] = {true, .9f, .1f};
    return input;
}

// Both modes run the configured sequences at the device writer.
void ai_touch_regions_use_only_profile_bindings() {
    for (const auto upper : {"", "X@25"}) {
        for (const auto lower : {"", "LB@60"}) {
            GamepadRuntimeConfig config;
            config.touch_sequence.upper = parse_button_sequence(upper);
            config.touch_sequence.lower = parse_button_sequence(lower);
            double now = 1;
            NativeGamepadController controller(config, &now);
            auto input = touching();
            for (int tick = 0; tick < 500; ++tick) {
                input.touchpad_fingers[0] = {true, .9f, tick < 150 ? .1f : .9f};
                input.touchpad_fingers[1] = {tick >= 300, .9f, .1f};
                const auto preparation = controller.begin_tick(input);
                require(!preparation.scope.touch_fire_active &&
                        !pipeline_contract::permits_assist(preparation.activation),
                        "touch alone cannot acquire aim");
                const auto output = controller.build_output_from_sampled_input();
                require(!output.rb && !output.y && !output.x && !output.lb && output.right_trigger == 0,
                        "controller must leave both regions to the shared sequence writer");
                now += .001;
            }
            input.rb = input.y = true;
            const auto manual = controller.build_output(input);
            require(manual.rb && manual.y, "physical R1 and triangle still pass through");
        }
    }
}

void touch_macro_randomized_short_long_lifecycle() {
    std::uint64_t total_steps=0;
    for (unsigned seed : {20261010u,19072026u}) {
        std::mt19937 random(seed);
        for (int scenario=0;scenario<64;++scenario) {
            GamepadRuntimeConfig config;
            config.auto_fire.enabled=(scenario%2)==0;
            config.auto_fire.manual_fire_activates_ai_aim=(scenario%3)==0;
            config.auto_fire.fire_output=(scenario%2)==0 ? "RB" : "RT";
            config.auto_fire.pulse_period_ms=100+random()%401;
            config.auto_fire.pulse_width_ms=1+random()%20;
            config.recoil.enabled=true;
            double now=60;
            NativeGamepadController controller(config,&now);
            auto input=touching();
            incident_fixture::TargetSpec spec;
            spec.observation_id=31;spec.selector_generation=1;
            spec.has_enemy_cue=spec.enemy_identity_confirmed=true;
            const int duration=(scenario%2)==0 ? 250 : 5000;
            int remaining=0;
            for (int tick=0;tick<duration;++tick) {
                now=60+tick*.001;
                if (remaining--<=0) {
                    remaining=10+random()%191;
                    input.connected=random()%10!=0;
                    input.touchpad_fingers={};
                    const int position=random()%5;
                    if (position==0) input.touchpad_fingers[0]={true,.9f,.6f};
                    if (position==1) input.touchpad_fingers[1]={true,.75f,.4f};
                    if (position==2) input.touchpad_fingers[0]={true,.9f,.601f};
                    if (position==3) input.touchpad_fingers[0]={true,.74f,.1f};
                    input.right_x=(static_cast<int>(random()%11)-5)*.001f;
                    input.right_y=(static_cast<int>(random()%11)-5)*.001f;
                }
                if (tick%8==0) controller.submit_vision_snapshot(
                    incident_fixture::observed_snapshot(spec,tick+1,now,20+random()%21,-10));
                const auto preparation=controller.begin_tick(input);
                require(!preparation.scope.touch_fire_active && !preparation.scope.touch_fire_pressed &&
                        !preparation.scope.touch_fire_released && !pipeline_contract::permits_assist(preparation.activation),
                        "unbound touches cannot acquire aim or generate fire edges");
                const auto out=controller.build_output_from_sampled_input();
                require(!out.rb && out.right_trigger == 0 && !out.y,
                        "unbound touches cannot synthesize any legacy button");
                require(std::isfinite(out.right_x) && std::isfinite(out.right_y) &&
                        std::hypot(out.right_x,out.right_y)<=1.00001f,"aim output must remain finite and bounded");
                require(std::fabs(controller.last_output_components().recoil_stick.y)<1e-6f,
                        "unbound contacts must not add recoil");
                if (input.connected) require(out.right_x==input.right_x && out.right_y==input.right_y,
                        "released/lower/outside touch must return exact physical sticks");
                ++total_steps;
            }
            controller.reset();input=touching();input.connected=false;now+=.1;
            const auto preparation=controller.begin_tick(input);
            require(preparation.activation==pipeline_contract::AssistActivation::Off,"reset/disconnect must discard touch lease");
            const auto out=controller.build_output_from_sampled_input();
            require(!out.rb && out.right_trigger==0 && !out.y,"reset/disconnect cannot replay a macro");
        }
    }
    require(total_steps==336000,"both independent seeds and all short/long scenarios must execute");
}

void sdl_contact_lifecycle() {
    struct Sample {
        int status = 0;
        std::uint8_t active = 1;
        float x = .9f, y = .1f;
    } samples[2];
    const auto read = +[](void* data, int pad, int finger, std::uint8_t* active,
                         float* x, float* y, float* pressure) -> int {
        require(pad == 0 && finger >= 0 && finger < 2, "query correct pad/finger slots");
        const auto& value = static_cast<Sample*>(data)[finger];
        *active = value.active; *x = value.x; *y = value.y; *pressure = 0;
        return value.status;
    };
    auto input = touching();
    input.touchpad_fingers = read_sdl_touchpad_fingers(samples, 2, read);
    require(input.touchpad_fingers[1].active && touch_sequence_regions(input) == 1,
            "SDL contacts reach the bound region without requiring pressure or click");
    samples[0].active = 0; samples[1].status = -1;
    input.touchpad_fingers = read_sdl_touchpad_fingers(samples, 2, read);
    require(!touch_sequence_regions(input),
            "release and failed read cannot retain the preceding touch");
    samples[0].active = 1; samples[0].x = std::numeric_limits<float>::infinity();
    require(!read_sdl_touchpad_fingers(samples, 2, read)[0].active, "reject invalid SDL coordinates");
    require(!read_sdl_touchpad_fingers(nullptr, 2, read)[0].active &&
            !read_sdl_touchpad_fingers(samples, 2, nullptr)[0].active,
            "missing controller or optional touch API produces no contact");
}

void ordered_touch_sequence() {
    const auto timed = parse_button_sequence("A@75,LB@10");
    TouchSequencePlayer looping;
    auto tick = [&](int ms, bool held) {
        GamepadOutputState output;
        looping.apply(timed, held, 50, TouchSequencePlayer::Clock::time_point{} +
            std::chrono::milliseconds(ms), output, true);
        return output;
    };
    require(tick(0,true).a && !tick(20,true).a && !tick(94,true).lb && tick(95,true).lb,
            "first step uses its own post-release delay");
    require(!tick(115,true).lb && !tick(124,true).a && tick(125,true).a,
            "the last step alone determines the wait before the next round");
    require(!tick(126,false).a && !tick(1000,false).lb && tick(1001,true).a,
            "releasing a looping sequence cancels, a new contact starts at step one");
    const auto steps = parse_button_sequence("LB,A,A,RT");
    TouchSequencePlayer player;
    const auto sample = [&](int ms, bool inside) {
        GamepadOutputState output;
        output.b = true;
        player.apply(steps, inside, 50, TouchSequencePlayer::Clock::time_point{} +
            std::chrono::milliseconds(ms), output);
        require(output.b, "sequence must preserve physical buttons");
        return output;
    };
    require(sample(0, true).lb && sample(19, false).lb, "one contact starts a complete sequence");
    require(!sample(20, false).lb && !sample(69, false).a, "50 ms between release and next press");
    require(sample(70, true).a && !sample(90, true).a, "a new contact during playback cannot enqueue another run");
    require(!sample(139, true).a && sample(140, true).a, "consecutive identical buttons have a release gap");
    require(!sample(350, true).a && sample(400, true).right_trigger == 1, "a delayed tick releases before advancing");
    sample(419, false);
    const auto last_release = sample(420, true);
    require(last_release.right_trigger == 0 && !last_release.lb && !sample(600, true).lb,
            "re-entry on the last release must not queue another run");
    sample(610, false);
    require(sample(611, true).lb, "a fresh contact rearms");
    GamepadRuntimeConfig config;
    config.touch_sequence.upper = steps;
    config.touch_sequence.lower = steps;
    double now = 1;
    NativeGamepadController controller(config, &now);
    auto physical = touching();
    require(!controller.build_output(physical).rb, "custom upper binding replaces legacy fire");
    physical.touchpad_fingers[0].y = .9f;
    require(!controller.build_output(physical).y, "custom lower binding replaces legacy triangle");
}

void auxiliary_triangle_output_contract() {
    auto physical = touching();
    auto frame = ControlFrame::begin(physical,
        pipeline_contract::ControllerTickId::from(1),
        pipeline_contract::EventSequence::from(1));
    OutputComposer composer;
    frame.auxiliary_buttons().triangle = true;
    require(composer.compose(frame) == OutputComposeStatus::InvalidInput,
            "synthetic triangle must have an authorized command header");
    auto& header = frame.auxiliary_buttons().header;
    header.controller_tick = frame.controller_tick();
    header.sequence = frame.sample_sequence();
    frame.auxiliary_dpad().header = header;
    frame.auxiliary_dpad().up = true;
    require(composer.compose(frame) == OutputComposeStatus::Ok &&
            composer.finalized_output()->y && composer.finalized_output()->dpad_up,
            "triangle and existing auxiliary dpad must compose together");
    require(composer.merge_auxiliary_actions({}, frame.auxiliary_buttons()) ==
                OutputComposeStatus::AlreadyFinalized,
            "auxiliary buttons cannot mutate finalized output");
    GamepadRuntimeConfig config;
    config.ai_aim.adapter_direct_mouse_manual = true;
    double now = 10;
    NativeGamepadController mouse(config, &now);
    physical.touchpad_fingers[0].y = .8f;
    require(!mouse.build_output(physical).y, "mouse mode ignores lower touch action");
}
} // namespace

void register_touchpad_fire_tests(native_test::Registry& registry) {
    registry.add_case("BaseEndToEnd", "ordered_touch_sequence", ordered_touch_sequence);
    registry.add_case("BaseEndToEnd", "touch_macro_randomized_short_long_lifecycle", touch_macro_randomized_short_long_lifecycle);
    registry.add_case("BaseEndToEnd", "ai_touch_regions_use_only_profile_bindings", ai_touch_regions_use_only_profile_bindings);
    registry.add_case("BaseContracts", "auxiliary_triangle_output_contract", auxiliary_triangle_output_contract);
    registry.add_case("BaseEndToEnd", "touch_fire_sdl_contact_lifecycle", sdl_contact_lifecycle);
}
