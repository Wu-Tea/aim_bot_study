#include "relay_delivery_feedback.h"
#include "vision_controller_adapter.h"
#include "controller_native/incident_fixture_support.h"
#include "vision_native/vision_engine.h"
#include "test_support/native_test_registry.h"
#include <deque>
#include <fstream>
#include <random>

namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
vision_native::DetectionBatch decoded(std::uint64_t frame, float confidence, float floor, bool friendly=false) {
    vision_native::DetectionBatch batch;
    batch.frame_width=640;batch.frame_height=512;batch.frame_id=frame;
    batch.captured_at_ns=1'000'000'000ull+frame*5'000'000ull;
    if(confidence>=floor) {
        vision_native::Detection d;d.x1=300;d.y1=244;d.x2=340;d.y2=304;
        d.conf=confidence;d.class_id=0;d.is_friendly=friendly;d.color_classified=true;
        batch.detections.push_back(d);
    }
    return batch;
}
bool weak_survives(float floor) {
    vision_native::VisionTargetSelector selector(640,512,190,true,.2f,.65f);
    selector.set_cue_identity_enabled(true);selector.set_enemy_cue_enabled(false);
    for(unsigned i=1;i<=3;++i)selector.select(decoded(i,.8f,floor));
    auto result=selector.select(decoded(4,.219f,floor));
    result.frame_updated=true;result.frame_id=4;result.captured_at_ns=1'020'000'000;
    if(result.has_target) {
        check(std::string(result.target_source)=="associated_weak","weak evidence was promoted");
        check(!result.fire_authority,"weak evidence cannot fire");
        const auto snapshot=runtime_app::adapt_vision_result(result);
        check(snapshot.selected_observation_id!=0 && snapshot.candidates.size()==1,"weak delivery lost geometry");
    }
    return result.has_target;
}

void fallback_matches_manual_curve() {
    using namespace controller_native;
    auto config = incident_fixture::base_config(40, 180);
    config.aim_response_curve.algorithm = AimResponseCurveAlgorithm::CodDynamicLegacyLut;
    auto& transfer = config.output_transfer;
    transfer.deadzone = 0;
    transfer.response_model = GameStickResponseModel::OutputLut;
    transfer.curve.algorithm = AimResponseCurveAlgorithm::CustomLut;
    transfer.curve.custom_count = 3;
    transfer.curve.custom_stick = {0, .5f, 1};
    transfer.curve.custom_response = {0, .25f, 1};

    for (bool follow : {false, true}) for (bool enable_transfer : {false, true}) {
        config.follow_response_curve = follow;
        transfer.enabled = enable_transfer;
        double now = 10;
        NativeGamepadController controller(config, &now);
        for (auto stick : {pipeline_contract::Vec2f{.20f, .12f}, {-.015f, 0}, {0, 0}, {-1, 1}}) {
            auto physical = incident_fixture::ads_input(stick.x, stick.y);
            physical.left_trigger = 0;
            physical.rb = false;
            physical.a = true;
            const auto normal = controller.build_output(physical);
            GamepadOutputState fallback;
            runtime_app::ManualRelay relay([&] { return physical; },
                [&](const GamepadOutputState& output) {
                    fallback = output;
                    return VirtualGamepadUpdateResult{};
                }, 1000, config);
            relay.start();
            relay.stop();
            check(fallback.right_x == normal.right_x && fallback.right_y == normal.right_y,
                  "relay fallback must match normal Off output for the selected manual curve");
            check(fallback.a && !fallback.rb && fallback.left_trigger == 0,
                  "manual fallback must preserve current physical buttons");
        }
    }
}
bool motion_after_known_manual(bool legacy, bool failed=false, bool overflow=false, bool reconnect=false) {
    using namespace controller_native;
    auto cfg=incident_fixture::base_config(40,180);
    cfg.ai_aim.ads_free_initial_scale=2400;cfg.ai_aim.body_free_initial_scale=2400;
    cfg.ai_aim.ads_response_time_ms=60;
    cfg.ai_aim.ads_snap_window_ms=60;cfg.ai_aim.ads_extension_budget_ms=100;
    cfg.auto_fire.ads_press_delay_ms=0;
    double now=10;NativeGamepadController c(cfg,&now);
    auto input=incident_fixture::ads_input(-.0117798f,.0274658f);
    incident_fixture::TargetSpec target;target.observation_id=54;target.selector_generation=11;
    target.body_width=40;target.body_height=60;target.aim_height_ratio=.2f;
    std::deque<float> delayed(9);float error=0;
    for(int tick=0;tick<=300;++tick) {
        now=10+tick*.001;
        error+=(-720.f-2400.f*delayed.front())*.001f;delayed.pop_front();
        if(tick%5==0)c.submit_vision_snapshot(incident_fixture::observed_snapshot(target,tick/5+1,now,error,0));
        auto output=c.build_output(input);delayed.push_back(output.right_x);
    }
    check(c.last_target_plan().bodylock_target_motion_valid,"fixture must have sustaining motion before fallback");
    const auto id=c.last_target_plan().target_id;
    runtime_app::ManualRelay::Deliveries deliveries;
    deliveries.count=1;deliveries.overflow=overflow;
    auto& actual=deliveries.values[0];actual.manual=true;
    actual.output.delivered=!failed;actual.output.reconnect_attempted=reconnect;
    actual.output.submitted_at_seconds=now;
    actual.output.delivered_right_x=input.right_x;actual.output.delivered_right_y=input.right_y;
    if(legacy)c.invalidate_delivery_history();
    else runtime_app::apply_relay_deliveries(c,deliveries);
    now+=.001;c.build_output(input);
    check(c.last_target_plan().target_id==id,"delivery feedback must not change target identity");
    check(c.last_target_plan().source_aim_px.x==c.last_target_plan().aim_px.x,"manual fallback changed anatomical point");
    return c.last_target_plan().bodylock_target_motion_valid;
}
}

void register_pulse_regression_tests(native_test::Registry& registry) {
    registry.add_case("BaseRuntimeFreshness", "translation_sequence_disconnect", [] {
        using namespace controller_native;
        GamepadRuntimeConfig config;
        config.touch_sequence.upper = parse_button_sequence("LT,A");
        config.touch_sequence.lower = parse_button_sequence("X,Y");
        PhysicalGamepadState physical;
        GamepadOutputState output;
        runtime_app::ManualRelay relay([&] { return physical; }, [&](const auto& sent) {
            output = sent;
            return VirtualGamepadUpdateResult{};
        }, 1000, config);
        physical.connected = true;
        physical.rb = true;
        physical.touchpad_fingers = {{{true, .9f, .3f}, {true, .9f, .8f}}};
        relay.translate_once(1);
        check(output.left_trigger == 1 && output.x && output.rb, "both regions compose with held physical keys");
        physical.connected = false;
        relay.translate_once(2);
        check(!output.left_trigger && !output.x && !output.rb, "disconnect releases sequence and physical keys");
        physical.connected = true;
        physical.touchpad_fingers = {};
        relay.translate_once(3);
        check(!output.left_trigger && !output.x && !output.a && !output.y && output.rb, "reconnect cannot resume an interrupted sequence");
    });
    registry.add_case("BaseRuntimeFreshness", "fallback_matches_manual_curve", fallback_matches_manual_curve);
    registry.add_case("BaseVisionSelection","pulse_decode_preserves_existing_weak_consumer",[] {
        check(!weak_survives(.40f),"old decode floor must reproduce loss");
        check(weak_survives(vision_native::VisionEngine::selector_decode_confidence_floor),"runtime erased a legal weak correspondence");
        vision_native::VisionTargetSelector cold(640,512,190,true,.2f,.65f);
        cold.set_cue_identity_enabled(true);cold.set_enemy_cue_enabled(false);
        for(unsigned frame=1;frame<30;++frame)
            check(!cold.select(decoded(frame,.30f,.20f)).has_target,"weak evidence acquired a cold identity");
        vision_native::VisionTargetSelector friendly(640,512,190,true,.2f,.65f);
        friendly.set_cue_identity_enabled(true);friendly.set_enemy_cue_enabled(false);
        for(unsigned frame=1;frame<30;++frame)
            check(!friendly.select(decoded(frame,.8f,.20f,true)).has_target,"friendly admitted");
    });
    registry.add_case("BaseRuntimeFreshness","pulse_known_manual_delivery_keeps_motion_unknown_work_resets",[] {
        check(!motion_after_known_manual(true),"old relay invalidation must reproduce lost motion");
        check(motion_after_known_manual(false),"known manual work erased motion");
        check(!motion_after_known_manual(false,true),"failed write must reset motion");
        check(!motion_after_known_manual(false,false,true),"journal overflow must reset motion");
        check(!motion_after_known_manual(false,false,false,true),"device recreation must reset motion");
    });
    registry.add_case("BaseRuntimeFreshness","pulse_relay_reports_actual_fallback_without_accepting_old_input",[] {
        using namespace controller_native;
        std::atomic<unsigned> writes{0};
        runtime_app::ManualRelay relay([] {return incident_fixture::ads_input(-.0117798f,.0274658f);},
            [&](const GamepadOutputState& output) {
                ++writes;VirtualGamepadUpdateResult r;r.delivered=true;
                r.delivered_right_x=output.right_x;r.delivered_right_y=output.right_y;
                r.submitted_at_seconds=std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();return r;
            },1000,{});
        relay.start();auto stale=relay.latest();relay.wait_next(stale.sequence);
        GamepadOutputState proposal;proposal.right_x=-.39f;proposal.left_trigger=1;
        const auto receipt=relay.submit(proposal,stale,0);
        relay.stop();const auto actual=relay.take_deliveries();
        check(!receipt.request_accepted && !receipt.output.delivered,"old input request was accepted");
        check(!actual.overflow && actual.count==writes,"actual device writes were omitted");
        double previous=0;
        for(size_t i=0;i<actual.count;++i) {
            const auto& d=actual.values[i];check(d.manual && d.output.delivered,"fallback mislabeled as failed AI");
            check(d.output.delivered_right_x==-.0117798f,"fallback changed manual authority");
            check(d.output.submitted_at_seconds>previous,"device history is not ordered");previous=d.output.submitted_at_seconds;
        }
        check(relay.take_deliveries().count==0,"delivery consumed twice");
    });
}
