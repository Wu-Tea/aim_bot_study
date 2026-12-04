#include "incident_fixture_support.h"
#include "aim_dynamics_shaper.h"
#include "transfer_manual_authority.h"
#include "pipeline_contract/target_acquisition.h"
#include "runtime_app/vision_controller_adapter.h"
#include "runtime_app/selection_execution_feedback.h"
#include "vision_native/target_selector.h"
#include "test_support/native_test_registry.h"

#include <chrono>
#include <deque>
#include <fstream>
#include <random>

namespace {
using namespace controller_native;
using namespace pipeline_contract;
void check(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }

vision_native::Detection body(float x, float y, float width = 50, float height = 140) {
    vision_native::Detection d;
    d.x1=x-width*.5f; d.x2=x+width*.5f;
    d.y1=y-height*.4f; d.y2=d.y1+height; d.conf=.96f;
    return d;
}
UserAimIntent direction(float x, float y, UserAimIntentPurpose purpose, bool gamepad=true) {
    UserAimIntent i;
    i.valid=i.aiming=i.has_direction=true; i.independent_axes=gamepad;
    i.strength=std::hypot(x,y); i.direction={x/i.strength,y/i.strength}; i.purpose=purpose;
    return i;
}

void selection_boundaries(const native_test::TestContext& context) {
    std::filesystem::create_directories(context.artifact_directory);
    std::ofstream csv(context.artifact_path("transfer-selection.csv"));
    csv << "seed,case,variant,sign,switched,selection_us\n";
    for (unsigned seed : {11112026u,985721u,240619u,771031u}) {
        std::mt19937 rng(seed);
        for (int run=0;run<40;++run) for(int variant=0;variant<9;++variant) for(float sign : {-1.f,1.f}) {
            const float a=variant==1 ? 0.f : -(40.f+rng()%15)*sign;
            const float b=(variant==4 ? 290.f : 60.f+rng()%35)*sign;
            const float y=256.f;
            vision_native::VisionTargetSelector selector(640,512);
            selector.set_cue_identity_enabled(run%2==0);
            vision_native::DetectionBatch batch;
            batch.frame_width=640;batch.frame_height=512;
            batch.captured_at_ns=1'000'000'000;
            batch.detections={body(320+a,y),body(320+b,y)};
            if(variant==3) { batch.detections[1].is_friendly=true; batch.detections[1].color_classified=true; }
            auto initial=direction(-sign,0,UserAimIntentPurpose::AcquireTarget);
            selector.select(batch,initial);
            batch.captured_at_ns+=10'000'000;
            auto first=selector.select(batch,initial);
            check(first.has_target && first.selected_detection_index==0,"must first own A");
            auto input=direction(variant==2 ? -sign : sign,0,UserAimIntentPurpose::CorrectCurrentTarget,variant!=5);
            if(variant==6) {input.valid=false;input.strength=0;}
            if(variant==7) input.purpose=UserAimIntentPurpose::HandoverTarget;
            if(variant==8) input.purpose=UserAimIntentPurpose::AcquireTarget;
            const auto start=std::chrono::steady_clock::now();
            batch.captured_at_ns+=10'000'000;
            const auto result=selector.select(batch,input);
            const double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
            const bool switched=result.selector_target_generation!=first.selector_target_generation;
            csv<<seed<<','<<run<<','<<variant<<','<<sign<<','<<switched<<','<<us<<'\n';
            check(result.has_target,"valid A must survive rejected challenger");
            check(switched==(variant==0||variant==7||variant==8),"transfer violated direction/body/source/admission boundary");
            if(switched) {
                check(result.selected_detection_index==1,"must transfer to B, never a midpoint");
                batch.captured_at_ns+=10'000'000;
                const auto again=selector.select(batch,input);
                check(again.selector_target_generation==result.selector_target_generation,
                    "held direction must not oscillate identity");
            }
        }
    }
}

void arbitration_boundaries(const native_test::TestContext& context) {
    std::filesystem::create_directories(context.artifact_directory);
    std::ofstream csv(context.artifact_path("transfer-arbitration.csv"));
    csv<<"seed,case,axis,manual,ai,authority,output,brake\n";
    for(unsigned seed : {11112026u,985721u,240619u,771031u}) {
        std::mt19937 rng(seed);
        for(int n=0;n<3000;++n) {
            const bool vertical=n%2, firing=n%3==0, cue=n%5==0, fresh=n%7!=0;
            const float manual=(.3f+float(rng()%700)/1000)*(n%4<2 ? 1.f:-1.f);
            const float ai=-std::copysign(.01f+float(rng()%400)/1000,manual);
            const float evidence=float(rng()%101)/100;
            const auto vec=[vertical](float v){return vertical?Vec2f{0,v}:Vec2f{v,0};};
            AssistControlStateMachineConfig config;config.use_gamepad_intent_for_arbitration=true;
            AssistControlStateMachine machine(config);
            AssistControlStateMachineInput in;
            in.activation=AssistActivation::Engaged;in.target_authoritative=true;
            in.target_id=in.selector_target_generation=1;in.mode=ControlMode::BodyLockFollow;
            in.visual_authority=evidence;in.firing=firing;in.cue_continuation=cue;in.fresh_observation=fresh;
            in.manual_stick=in.filtered_manual_stick=vec(manual);in.manual_axis_activity=vec(1);
            in.carried_acquisition_x=!vertical;in.carried_acquisition_y=vertical;
            in.ai_stick=vec(ai);
            const float error_sign=std::copysign(1.f,(vertical?-1:1)*ai);
            in.target_error_px=vec(-error_sign*4);
            (void)machine.update(in);
            in.target_error_px=vec(error_sign*4);
            const auto result=machine.update(in);
            const float out=vertical?result.stick.y:result.stick.x;
            const float ratio=vertical&&manual<0 ? (firing?0.f:.1f):.35f;
            check(out*manual>0 && std::fabs(out)>=std::fabs(manual)*(1-ratio)-1e-6f,
                "brake reversed or overpowered strong manual");
            check(std::fabs(out)<=std::fabs(manual)+1e-6f,"brake accelerated outward motion");
            if(cue||evidence<=.65f||(vertical&&manual<0&&firing))
                check(std::fabs(out-manual)<1e-6f,"uncertain evidence or recoil changed carried authority");
            for(int purpose=0;purpose<3;++purpose) {
                auto classified=in;
                classified.carried_acquisition_x=!vertical && purpose==0;
                classified.carried_acquisition_y=vertical && purpose==0;
                classified.manual_correction_x=!vertical && purpose==1;
                classified.manual_correction_y=vertical && purpose==1;
                AssistControlStateMachine other(config);
                const auto equivalent=other.update(classified);
                check(std::fabs((vertical?equivalent.stick.y:equivalent.stick.x)-out)<1e-6f,
                    "randomized braking changed with gesture origin or history");
            }
            auto exit=in;exit.manual_exit_requested=true;
            const auto escaped=machine.update(exit);
            check(std::fabs((vertical?escaped.stick.y:escaped.stick.x)-manual)<1e-6f,"explicit exit was braked");
            csv<<seed<<','<<n<<','<<vertical<<','<<manual<<','<<ai<<','<<evidence<<','<<out<<','<<(out!=manual)<<'\n';
        }
    }
}

void cooperation_lifecycle() {
    AssistControlStateMachineConfig config;config.use_gamepad_intent_for_arbitration=true;
    const auto input=[] {
        AssistControlStateMachineInput in;
        in.activation=AssistActivation::Engaged;in.target_authoritative=in.fresh_observation=true;
        in.target_id=in.selector_target_generation=1;in.mode=ControlMode::BodyLockFollow;
        in.visual_authority=1;in.manual_stick=in.filtered_manual_stick={.6f,0};
        in.manual_axis_activity={1,0};in.carried_acquisition_x=true;
        in.target_error_px={4,0};in.ai_stick={.2f,0};return in;
    };
    for(int boundary=0;boundary<8;++boundary) {
        AssistControlStateMachine machine(config);auto in=input();
        (void)machine.update(in);
        in.target_error_px={0,0};
        (void)machine.update(in);
        in.fresh_observation=false;
        (void)machine.update(in);
        in.fresh_observation=true;in.target_error_px={-4,0};in.ai_stick={-.2f,0};
        const float brake=machine.update(in).stick.x;
        check(brake>.39f && brake<.6f,"local opposing proposal did not brake");
        if(boundary==0)in.fresh_observation=false;
        if(boundary==1)in.selector_target_generation=in.target_id=2;
        if(boundary==2)in.observation_gap=true;
        if(boundary==3)in.cue_continuation=true;
        if(boundary==4)in.manual_exit_requested=true;
        if(boundary==5)in.activation=AssistActivation::Off;
        if(boundary==6)in.manual_stick.x=in.filtered_manual_stick.x=-.6f;
        if(boundary==7) {in.manual_stick.y=in.filtered_manual_stick.y=.5f;in.manual_axis_activity.y=1;in.manual_correction_y=true;}
        const auto out=machine.update(in);
        const float expected=boundary==0||boundary==1||boundary==7 ? brake:boundary==6 ? -.6f:.6f;
        check(std::fabs(out.stick.x-expected)<1e-6f,"cooperation changed across identity/gap/exit/axis boundary");
    }
    // Current work, not a remembered crossing or gesture origin, owns friction.
    AssistControlStateMachine machine(config);auto in=input();
    in.target_error_px={-4,0};in.ai_stick={-.2f,0};
    const float first=machine.update(in).stick.x;
    check(first>.39f && first<.6f,"first observation used a different local brake rule");
}

void selection_cost(const native_test::TestContext& context) {
    std::filesystem::create_directories(context.artifact_directory);
    std::ofstream csv(context.artifact_path("transfer-cost.csv"));
    csv<<"repeat,candidates,gamepad_geometry,mean_us\n";
    for(int repeat=0;repeat<3;++repeat)for(int count : {1,2,8,16})for(bool enabled : {false,true}) {
        vision_native::VisionTargetSelector selector(640,512,180);
        vision_native::DetectionBatch batch;batch.frame_width=640;batch.frame_height=512;
        batch.detections.push_back(body(320,256));
        for(int i=1;i<count;++i) {
            const float angle=6.2831853f*(i-1)/(count-1);
            batch.detections.push_back(body(320+110*std::cos(angle),256+110*std::sin(angle),30,100));
        }
        selector.select(batch);selector.select(batch);
        auto input=direction(1,0,UserAimIntentPurpose::CorrectCurrentTarget,enabled);
        for(int i=0;i<100;++i)(void)selector.select(batch,input);
        const auto start=std::chrono::steady_clock::now();
        for(int i=0;i<10000;++i) {
            const auto result=selector.select(batch,input);
            check(result.has_target && result.selected_detection_index==0,
                "cost comparison must keep identical in-body selection");
        }
        const double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count()/10000;
        csv<<repeat<<','<<count<<','<<enabled<<','<<us<<'\n';
    }
}

void selection_all_directions() {
    for(int n=0;n<16;++n) {
        const float angle=6.2831853f*n/16, x=std::cos(angle), y=std::sin(angle);
        vision_native::VisionTargetSelector selector(640,512,180);
        vision_native::DetectionBatch batch;batch.frame_width=640;batch.frame_height=512;
        batch.detections.push_back(body(320-100*x,256-100*y));
        selector.select(batch);const auto first=selector.select(batch);
        check(first.has_target,"directional fixture must own A");
        batch.detections.push_back(body(320+80*x,256+80*y));
        const auto result=selector.select(batch,direction(x,y,UserAimIntentPurpose::CorrectCurrentTarget));
        check(result.has_target && result.selected_detection_index==1 &&
            result.selector_target_generation!=first.selector_target_generation,
            "outward transfer failed on vertical or diagonal geometry");
    }
}

// A may remain an owned weak observation while only B passes pickup. Candidate
// count must not change the meaning of the same outward gamepad gesture.
void weak_transfer_boundaries() {
    for (bool fusion : {false,true}) for (float sign : {-1.f,1.f})
    for (float confidence : {.96f,.4f,.3f,.2f}) for (int variant=0;variant<6;++variant) {
        vision_native::VisionTargetSelector selector(640,512);
        selector.set_cue_identity_enabled(fusion);
        vision_native::DetectionBatch batch;
        batch.frame_width=640;batch.frame_height=512;batch.captured_at_ns=1'000'000'000;
        const float ax=variant==1 ? 320.f : 320.f-60*sign;
        batch.detections={body(ax,256)};
        selector.select(batch);batch.captured_at_ns+=10'000'000;
        const auto first=selector.select(batch);
        check(first.has_target,"weak transfer fixture must own A");
        batch.detections[0].conf=confidence;
        batch.detections.push_back(body(320+60*sign,256));
        if(variant==3)batch.detections[1].is_friendly=true;
        if(variant==4)batch.detections.push_back(body(320-100*sign,256));
        auto intent=direction(variant==2?-sign:sign,0,UserAimIntentPurpose::CorrectCurrentTarget,variant!=5);
        for(int frame=0;frame<6;++frame) {
            batch.captured_at_ns+=10'000'000;
            const auto result=selector.select(batch,intent);
            const bool expected=variant==0||variant==4;
            check(result.has_target,"weak A or valid B must remain available");
            check((result.selector_target_generation!=first.selector_target_generation)==expected,
                "weak/single/multiple admission changed transfer authority");
            if(expected)check(result.selected_detection_index==1,"outward gesture did not choose aligned B");
        }
    }
}

// Two consecutive observed Apex boxes from frames 9333/9334. The runtime log
// places them outside the ordinary pickup envelope during a leftward pull.
void directed_initial_pickup() {
    // The pointing axis owns arrival, including a moving target's reversal.
    // The other axis and a new departure gesture keep their manual authority.
    for (float sign : {-1.f, 1.f}) {
        AssistControlStateMachineConfig config;
        config.use_gamepad_intent_for_arbitration = true;
        AssistControlStateMachine machine(config);
        AssistControlStateMachineInput in;
        in.activation = AssistActivation::Engaged;
        in.target_authoritative = in.physical_ads_held = true;
        in.target_id = in.selector_target_generation = 1;
        in.mode = ControlMode::BodyLockFollow;
        in.manual_stick = in.filtered_manual_stick = {sign * .4f, .45f};
        in.manual_axis_activity = {1, 1};
        in.directed_pickup_direction = {sign, 0};
        auto out = machine.update(in);
        check(out.stick.x == 0.f && out.stick.y == .45f,
            "directed arrival must own only the pointing axis");
        in.directed_pickup_direction = {};
        in.ai_stick.x = -sign * .2f;
        check(machine.update(in).stick.x == in.ai_stick.x,
            "a moving target may reverse while the original pointing stick is held");
        in.transfer_manual_authority.x = 1.f;
        check(machine.update(in).stick.x * sign > 0.f,
            "directional handover to a visible alternative must spend the pointing gesture");
    }
    for (bool fusion : {false, true}) {
        for (int variant = 0; variant < 10; ++variant) {
            vision_native::VisionTargetSelector selector(640, 512);
            selector.set_cue_identity_enabled(fusion);
            vision_native::DetectionBatch batch;
            batch.frame_width = 640; batch.frame_height = 512;
            for (unsigned n = 0; n < 2; ++n) {
                auto d = body(25, 230);
                d.x1 = n ? 8.375f : 6.51562f; d.x2 = n ? 43.f : 40.8125f;
                d.y1 = n ? 196.625f : 193.375f; d.y2 = n ? 267.75f : 269.25f;
                d.conf = n ? .660156f : .580566f;
                batch.frame_id = 9333 + n; batch.captured_at_ns = 10'000'000'000ull + n * 6'000'000ull;
                auto i = direction(variant == 3 ? .381f : -.381f, 0, UserAimIntentPurpose::AcquireTarget);
                i.directed_pickup_epoch = variant == 1 ? 0 : 7;
                i.timestamp.value = batch.captured_at_ns * 1e-9;
                if (variant == 2) i.strength = .15f;
                if (variant == 4) i.timestamp.value -= .050;
                if (variant == 5 && n) ++i.directed_pickup_epoch;
                if (variant == 6) d.is_friendly = true;
                if (variant == 7) i.independent_axes = false;
                if (variant == 8) i.valid = false;
                batch.detections = {d};
                if (variant == 9) batch.detections.push_back(body(100,256));
                const auto result = selector.select(batch, i);
                const bool confirmed = n == 1 && variant == 0;
                if (result.has_target != confirmed) throw std::runtime_error(
                    "directed pickup mismatch: fusion=" + std::to_string(fusion) +
                    " variant=" + std::to_string(variant) + " frame=" + std::to_string(n) +
                    " ranking=" + result.selection_diagnostics.ranking_reason +
                    " outcome=" + result.selection_diagnostics.outcome);
                check(result.directed_pickup_epoch == (confirmed ? 7u : 0u),
                    "only a confirmed direct person can authorize this held LT");
                if (confirmed) {
                    for (int tick = 0; tick < 4; ++tick) {
                        ++batch.frame_id;
                        batch.captured_at_ns += 6'000'000ull;
                        i.timestamp.value = batch.captured_at_ns * 1e-9;
                        i.directed_pickup_epoch = tick == 0 ? 0 : 8;
                        i.aiming = tick != 0;
                        i.strength = tick < 2 ? 0.f : .381f;
                        const auto repeat = selector.select(batch, i);
                        check(repeat.has_target == (tick == 3) &&
                            repeat.directed_pickup_epoch == (tick == 3 ? 8u : 0u),
                            "repeat LT requires new directional evidence for a still-visible outside person");
                    }
                }
            }
        }
    }
    for (bool spent : {false, true}) {
        auto config = incident_fixture::base_config(40,150);
        config.ai_aim.normalized_assist_parameters = true;
        config.ai_aim.aim_response_initial_scale = 1800.f;
        config.ai_aim.aim_response_effect_delay_ms = 9.f;
        config.aim_response_curve.algorithm = AimResponseCurveAlgorithm::Linear;
        double now = 10;
        NativeGamepadController controller(config, &now);
        vision_native::VisionTargetSelector selector(640,512);
        auto physical = incident_fixture::ads_input();
        physical.left_trigger = 0;
        controller.build_output(physical);
        physical = incident_fixture::ads_input(-.4f,0);
        now += .005;
        controller.build_output(physical);
        if (spent) { now += .4; controller.build_output(physical); }
        for (unsigned n = 0; n < 4; ++n) {
            now += .006;
            const auto prep = controller.begin_tick(physical);
            auto i = direction(-.4f,0,UserAimIntentPurpose::AcquireTarget);
            i.timestamp.value = now - .001; i.directed_pickup_epoch = prep.directed_pickup_epoch;
            vision_native::DetectionBatch batch;
            batch.frame_id = n+1; batch.frame_width=640;batch.frame_height=512;
            batch.captured_at_ns = static_cast<std::uint64_t>(std::llround(now*1e9));
            batch.detections = {body(35,256)};
            auto result = selector.select(batch,i);
            result.frame_id=batch.frame_id; result.frame_updated=true;
            result.captured_at_ns=result.result_at_ns=batch.captured_at_ns;
            controller.submit_vision_snapshot(runtime_app::adapt_vision_result(result));
            controller.build_output_from_sampled_input();
        }
        const auto& plan = controller.last_target_plan();
        check(plan.target_id && plan.aim_authority > 0.f &&
            plan.mode == (spent ? ControlMode::BodyLockFollow : ControlMode::AdsAcquire),
            "an outside person must use the current LT opportunity or follow after expiry");
        check(controller.last_output_components().requested_assist_stick.x < 0.f,
            "directed outside pickup must reach the controller output proposal");
        // Same stationary person, 1 kHz control, 6 ms captures and a delayed
        // horizontal camera. Re-render the box from the delivered command so
        // a held stick that refills the brake moves the person out of center.
        float screen_x = 35.f;
        std::array<float, 9> delayed{};
        for (unsigned tick = 0; tick < 2500; ++tick) {
            now += .001;
            const auto prep = controller.begin_tick(physical);
            if (tick % 6 == 0) {
                auto i = direction(-.4f, 0, prep.intent.right_purpose);
                i.timestamp.value = now - .001;
                i.directed_pickup_epoch = prep.directed_pickup_epoch;
                vision_native::DetectionBatch batch;
                batch.frame_width = 640; batch.frame_height = 512;
                batch.frame_id = 5 + tick / 6;
                batch.captured_at_ns = static_cast<std::uint64_t>(std::llround(now * 1e9));
                if (screen_x >= 0 && screen_x < 640)
                    batch.detections = {body(screen_x, 256)};
                auto result = selector.select(batch, i);
                result.frame_id = batch.frame_id; result.frame_updated = true;
                result.captured_at_ns = result.result_at_ns = batch.captured_at_ns;
                controller.submit_vision_snapshot(runtime_app::adapt_vision_result(result));
            }
            const auto output = controller.build_output_from_sampled_input();
            const auto slot = tick % delayed.size();
            screen_x -= 1.8f * delayed[slot];
            delayed[slot] = output.right_x;
            if (tick >= 2000)
                check(controller.last_target_plan().selector_target_generation == 1 &&
                    controller.last_target_plan().mode == ControlMode::BodyLockFollow &&
                    std::fabs(screen_x - 320.f) <= 8.f,
                    "held pointing stick must settle on the same stationary person");
        }
        physical.right_x = .7f;
        now += .001;
        check(controller.build_output(physical).right_x > 0.f,
            "reversing a directed pickup gesture must recover the manual axis immediately");
    }
}

void eligible_pickup_confirmation() {
    directed_initial_pickup();
    for(bool fusion : {false,true})for(float base : {150.f,190.f})
    for(int variant=0;variant<5;++variant) {
        vision_native::VisionTargetSelector selector(640,512,base);
        selector.set_cue_identity_enabled(fusion);
        vision_native::DetectionBatch batch;
        batch.frame_width=640;batch.frame_height=512;batch.captured_at_ns=1'000'000'000;
        const float radius=target_scaled_pickup_radius(base,140.f/512);
        batch.detections={body(320,256),body(320+radius+(variant==1?-5.f:5.f),256)};
        if(variant==2)batch.detections[1].is_friendly=true;
        if(variant==3)batch.detections[1].conf=.3f;
        if(variant==4)batch.detections[0].conf=.45f;
        const auto first=selector.select(batch);
        check(first.detections.size()==2,"outside candidate was removed from detection output");
        check(first.has_target==(variant!=1 && variant!=4),"confirmation used ineligible detection count");
        if(first.has_target)check(first.selected_detection_index==0,"outside target stole center ownership");
        batch.captured_at_ns+=10'000'000;
        const auto second=selector.select(batch);
        check(second.has_target,"credible confirmation did not finish on second capture");
        check(second.detections[1].handover_candidate==(variant!=2 && variant!=3),"manual departure evidence lost a valid full-capture alternative");
    }
}

void transfer_permission_boundaries() {
    for(bool fusion : {false,true})for(float sign : {-1.f,1.f})for(bool vertical : {false,true})
    for(int variant=0;variant<9;++variant) {
        vision_native::VisionTargetSelector selector(640,512);
        selector.set_cue_identity_enabled(fusion);
        vision_native::DetectionBatch batch;batch.frame_width=640;batch.frame_height=512;
        batch.frame_id=1;batch.captured_at_ns=1'000'000'000;batch.detections={body(320,256)};
        selector.select(batch);batch.frame_id++;batch.captured_at_ns+=10'000'000;
        const float distance=variant==3 ? (vertical?230.f:290.f) : vertical ? 150.f : 100.f;
        batch.detections.push_back(body(320+(vertical?0:distance*sign),256+(vertical?-distance*sign:0)));
        if(variant==1)batch.detections[1].is_friendly=true;
        if(variant==2)batch.detections[1].conf=.3f;
        if(variant==4)batch.detections[1]=batch.detections[0];
        auto result=selector.select(batch);result.frame_updated=true;
        result.frame_id=batch.frame_id;result.captured_at_ns=batch.captured_at_ns;
        auto snapshot=runtime_app::adapt_vision_result(result);
        TargetPlan plan;plan.mode=ControlMode::BodyLockFollow;plan.target_id=1;
        plan.source_frame_id=snapshot.frame_id;plan.selector_target_generation=snapshot.selector_target_generation;
        if(variant==5)plan.observation_gap=true;
        if(variant==6)++plan.source_frame_id;
        if(variant==7)++plan.selector_target_generation;
        if(variant==8)plan.cue_continuation=true;
        IntentFilterConfig fc;fc.gamepad_right_stick_curve=true;IntentFilter filter(fc);
        const auto vec=[vertical](float v){return vertical?Vec2f{0,v}:Vec2f{v,0};};
        const auto input=filter.update({},vec(sign*.6f),true,false,1.02,true);
        const auto authority=transfer_manual_authority(snapshot,plan,input);
        const bool allowed=variant==0 || variant==3;
        if((vertical?authority.y:authority.x)!=(allowed?1.f:0.f))
            throw std::runtime_error("transfer qualification mismatch: fusion="+std::to_string(fusion)+
                " sign="+std::to_string(sign)+" vertical="+std::to_string(vertical)+
                " variant="+std::to_string(variant)+" selected="+std::to_string(result.has_target)+
                " alternative="+std::to_string(result.detections[1].handover_candidate)+
                " authority="+std::to_string(vertical?authority.y:authority.x));
        check((vertical?authority.x:authority.y)==0,"alternative revoked orthogonal authority");
        const auto reverse=filter.update({},vec(-sign*.6f),true,false,1.021,true);
        const auto revoked=transfer_manual_authority(snapshot,plan,reverse);
        check(revoked.x==0&&revoked.y==0,"old capture's rightward alternative leaked into reversed input");
        AssistControlStateMachineConfig ac;ac.use_gamepad_intent_for_arbitration=true;
        AssistControlStateMachine machine(ac);AssistControlStateMachineInput in;
        in.activation=AssistActivation::Engaged;in.target_authoritative=true;
        in.target_id=in.selector_target_generation=1;in.mode=ControlMode::BodyLockFollow;in.visual_authority=1;
        in.manual_stick=in.filtered_manual_stick=vec(sign*.6f);in.manual_axis_activity=vec(1);
        in.target_error_px=vec(1);in.ai_stick=vec(-sign*.2f);in.transfer_manual_authority=authority;
        const auto out=machine.update(in);
        if(allowed)check(std::fabs((vertical?out.stick.y:out.stick.x)-sign*.6f)<1e-6f,"old target braked qualified transfer");
        else check(std::fabs(vertical?out.stick.y:out.stick.x)<.6f,"unqualified alternative disabled normal brake");
    }
}

void full_capture_manual_range() {
    for(bool fusion : {false,true})for(float base : {150.f,190.f})for(float sign : {-1.f,1.f}) {
        vision_native::VisionTargetSelector selector(640,512,base);
        selector.set_cue_identity_enabled(fusion);
        vision_native::DetectionBatch batch;batch.frame_width=640;batch.frame_height=512;
        batch.captured_at_ns=1'000'000'000;
        batch.detections={body(320+290*sign,256)};
        // Full-capture calculation does not enlarge active acquisition, even
        // after repeated observations or explicit input toward the far person.
        for(int tick=0;tick<20;++tick){
            batch.captured_at_ns+=10'000'000;
            const auto result=selector.select(batch,direction(sign*.6f,0,UserAimIntentPurpose::AcquireTarget));
            check(result.detections.size()==1 && !result.has_target,"full-capture alternative expanded AI pickup range");
        }
    }
}

void cooperation_rule_consistency() {
    AssistControlStateMachineConfig config;config.use_gamepad_intent_for_arbitration=true;
    for(float error : {-20.f,-4.f,0.f,4.f,20.f}) {
        float reference=0;
        for(int purpose=0;purpose<3;++purpose) {
            AssistControlStateMachine machine(config);
            AssistControlStateMachineInput in;
            in.activation=AssistActivation::Engaged;in.target_authoritative=in.fresh_observation=true;
            in.target_id=in.selector_target_generation=1;in.mode=ControlMode::BodyLockFollow;
            in.visual_authority=1;in.manual_stick=in.filtered_manual_stick={.6f,0};
            in.manual_axis_activity={1,0};in.carried_acquisition_x=purpose==0;
            in.manual_correction_x=purpose==1;in.target_error_px={error,0};in.ai_stick={-.2f,0};
            const float output=machine.update(in).stick.x;
            if(purpose==0)reference=output;
            check(std::fabs(output-reference)<1e-6f,"BodyLock brake depends on gesture origin");
            check(output>=.39f-1e-6f && output<=.6f,"BodyLock revoked strong manual direction");
            if(std::fabs(error)>=config.capture_settle_radius_px)
                check(std::fabs(output-.6f)<1e-6f,"distant target braked an outward gesture");
        }
    }
}

void center_noise_brake_continuity(const native_test::TestContext& context) {
    std::filesystem::create_directories(context.artifact_directory);
    std::ofstream csv(context.artifact_path("transfer-noise.csv"));
    csv<<"seed,output_low,output_high,range\n";
    AssistControlStateMachineConfig config;config.use_gamepad_intent_for_arbitration=true;
    for(unsigned seed : {11112026u,985721u,240619u,771031u}) {
        std::mt19937 rng(seed);
        AssistControlStateMachine machine(config);AimDynamicsShaper shaper;
        AssistControlStateMachineInput in;
        in.activation=AssistActivation::Engaged;in.target_authoritative=true;
        in.target_id=in.selector_target_generation=1;in.mode=ControlMode::BodyLockFollow;
        in.visual_authority=1;in.manual_stick=in.filtered_manual_stick={.6f,0};
        in.manual_axis_activity={1,0};in.carried_acquisition_x=true;in.ai_stick={-.2f,0};
        float low=1,high=-1;
        for(int tick=0;tick<8000;++tick) {
            in.fresh_observation=tick%8==0;
            if(in.fresh_observation)in.target_error_px.x=float(int(rng()%21)-10)*.001f;
            const auto out=machine.update(in);
            const float value=shaper.shape_ownership(out.stick,in.manual_stick,in.ai_stick,.001f,true,out.target_changed).x;
            if(tick>100){low=std::min(low,value);high=std::max(high,value);}
        }
        check(high-low<.001f,"subpixel sign noise switched braking on and off");
        csv<<seed<<','<<low<<','<<high<<','<<high-low<<'\n';
    }
}

void local_brake_release_continuity() {
    for(bool vertical : {false,true})for(float sign : {-1.f,1.f})for(bool aligned : {false,true})
    for(bool alternative : {false,true}) {
        IntentFilterConfig fc;fc.gamepad_right_stick_curve=true;IntentFilter filter(fc);
        AssistControlStateMachineConfig config;config.use_gamepad_intent_for_arbitration=true;
        AssistControlStateMachine machine(config);
        const auto vec=[vertical](float v){return vertical?Vec2f{0,v}:Vec2f{v,0};};
        float previous=0,max_step=0;
        for(int tick=0;tick<=2000;++tick) {
            const float manual=sign*(tick<=1000?tick:2000-tick)*.0005f;
            const auto intent=filter.update({},vec(manual),true,false,1+tick*.001,true);
            AssistControlStateMachineInput in;
            in.activation=AssistActivation::Engaged;in.target_authoritative=true;
            in.target_id=in.selector_target_generation=1;in.mode=ControlMode::BodyLockFollow;
            in.visual_authority=1;in.fresh_observation=tick%8==0;
            in.manual_stick=vec(manual);in.filtered_manual_stick=intent.filtered_right;
            in.manual_axis_activity={intent.right_x.activity,intent.right_y.activity};
            if(alternative)in.transfer_manual_authority=in.manual_axis_activity;
            in.ai_stick=vec((aligned?sign:-sign)*.4f);
            in.target_error_px=vec(4);
            // A strong orthogonal gesture must not alter this axis's authority.
            if(vertical){in.manual_stick.x=.9f;in.manual_axis_activity.x=1;}
            else {in.manual_stick.y=.9f;in.manual_axis_activity.y=1;}
            const auto result=machine.update(in);
            const float output=vertical?result.stick.y:result.stick.x;
            if(tick)max_step=std::max(max_step,std::fabs(output-previous));
            previous=output;
            if(std::fabs(manual)<=.15f)
                check(std::fabs(output-(aligned?sign:-sign)*.4f)<1e-6f,"release failed to yield to target work");
            if(std::fabs(manual)>=.3f) {
                check(output*manual>0,"orthogonal gesture revoked held direction");
                if(!aligned)check(std::fabs(output)>=std::fabs(manual)*.65f-1e-6f,"local brake exceeded manual budget");
                else check(std::fabs(output)>=std::max(.4f,std::fabs(manual))-1e-6f,"aligned supplement lost required work");
            }
        }
        check(max_step<.02f,"supplement/brake release introduced an output cliff");
    }
}

void transfer_permission_cost(const native_test::TestContext& context) {
    std::filesystem::create_directories(context.artifact_directory);
    std::ofstream csv(context.artifact_path("transfer-permission-cost.csv"));
    csv<<"candidates,eligible_last,mean_us\n";
    for(int count : {1,16,64,256})for(bool eligible : {false,true}) {
        ControllerVisionSnapshot snapshot;snapshot.selector_identity_protocol=true;
        snapshot.frame_id=snapshot.selector_target_generation=1;
        snapshot.state.screen_center_x=320;snapshot.state.screen_center_y=256;
        snapshot.candidates.resize(count);
        auto& last=snapshot.candidates.back();last.valid=true;last.handover_candidate=eligible;
        last.body_box_px={400,180,50,140};
        TargetPlan plan;plan.target_id=plan.source_frame_id=plan.selector_target_generation=1;
        plan.mode=ControlMode::BodyLockFollow;
        IntentState intent;intent.independent_right_axes=true;intent.right_x.activity=1;
        float total=0;
        const auto start=std::chrono::steady_clock::now();
        for(int tick=0;tick<100000;++tick) {
            intent.filtered_right.x=tick%2 ? .6f:-.6f;
            total+=transfer_manual_authority(snapshot,plan,intent).x;
        }
        const double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count()/100000;
        check(total==(eligible?50000.f:0.f),"permission cost fixture skipped current intent");
        csv<<count<<','<<eligible<<','<<us<<'\n';
    }
}

// Keep A, manual input and the solver proposal fixed. Only the candidate
// evidence changes; this isolates permission chatter from camera dynamics.
void transfer_candidate_flicker(const native_test::TestContext& context) {
    std::filesystem::create_directories(context.artifact_directory);
    std::ofstream csv(context.artifact_path("transfer-candidate-flicker.csv"));
    csv<<"seed,duration,hz,variant,grant_changes,output_low,output_high\n";
    for(unsigned seed : {11112026u,985721u,90327u,440901u})
    for(int duration : {1300,8000})for(int hz : {90,144,240})for(int variant=0;variant<4;++variant) {
        std::mt19937 rng(seed);
        vision_native::VisionTargetSelector selector(640,512);selector.set_cue_identity_enabled(true);
        vision_native::DetectionBatch batch;batch.frame_width=640;batch.frame_height=512;
        batch.frame_id=1;batch.captured_at_ns=1'000'000'000;batch.detections={body(319,256)};
        const auto first=selector.select(batch);
        AssistControlStateMachineConfig ac;ac.use_gamepad_intent_for_arbitration=true;
        ac.capture_settle_radius_px=GamepadRuntimeConfig{}.ai_aim.arrival_radius_px;
        AssistControlStateMachine machine(ac);AimDynamicsShaper shaper;
        IntentFilterConfig fc;fc.gamepad_right_stick_curve=true;IntentFilter filter(fc);
        ControllerVisionSnapshot snapshot;TargetPlan plan;
        plan.target_id=1;plan.mode=ControlMode::BodyLockFollow;
        double next_capture=0;bool granted=false;int changes=0;float previous_grant=0;
        float low=1,high=-1;
        for(int tick=0;tick<duration;++tick) {
            const auto intent=filter.update({},{.6f,0},true,false,1+tick*.001,true);
            const bool fresh=tick*.001+1e-9>=next_capture;
            if(fresh) {
                next_capture+=1./hz;++batch.frame_id;batch.captured_at_ns=1'010'000'000ull+tick*1'000'000ull;
                batch.detections={body(319,256)};
                const bool on=tick==0 || (variant==0 ? batch.frame_id%3==0 : rng()%3==0);
                if(variant<2) {if(on)batch.detections.push_back(body(460,256));}
                if(variant==2){auto b=body(460,256);b.conf=on?.43f:.41f;batch.detections.push_back(b);}
                if(variant==3)batch.detections.push_back(body(320+target_scaled_pickup_radius(150,140.f/512)+(on?-.25f:.25f),256));
                auto result=selector.select(batch,direction(.6f,0,UserAimIntentPurpose::CorrectCurrentTarget));
                check(result.has_target && result.selector_target_generation==first.selector_target_generation,"candidate chatter switched A identity");
                result.frame_updated=true;result.frame_id=batch.frame_id;result.captured_at_ns=batch.captured_at_ns;
                snapshot=runtime_app::adapt_vision_result(result);
                plan.source_frame_id=snapshot.frame_id;plan.selector_target_generation=snapshot.selector_target_generation;
            }
            AssistControlStateMachineInput in;
            in.activation=AssistActivation::Engaged;in.target_authoritative=true;in.fresh_observation=fresh;
            in.target_id=1;in.selector_target_generation=plan.selector_target_generation;
            in.mode=ControlMode::BodyLockFollow;in.visual_authority=1;
            in.manual_stick=in.filtered_manual_stick={.6f,0};in.manual_axis_activity={1,0};
            in.target_error_px={-1,0};in.ai_stick={-.2f,0};
            in.transfer_manual_authority=transfer_manual_authority(snapshot,plan,intent);
            granted|=in.transfer_manual_authority.x>0;
            changes+=in.transfer_manual_authority.x!=previous_grant;
            previous_grant=in.transfer_manual_authority.x;
            const auto decision=machine.update(in);
            const float out=shaper.shape_ownership(decision.stick,in.manual_stick,in.ai_stick,.001f,true,decision.target_changed).x;
            if(granted){low=std::min(low,out);high=std::max(high,out);
                check(std::fabs(out-.6f)<1e-6f,"candidate flicker reintroduced braking during the same gesture");}
        }
        check(granted,"flicker fixture never exercised departure");
        csv<<seed<<','<<duration<<','<<hz<<','<<variant<<','<<changes<<','<<low<<','<<high<<'\n';
    }
}

void transfer_gesture_lifetime() {
    for(bool vertical : {false,true})for(float sign : {-1.f,1.f})for(int ending=0;ending<10;++ending) {
        const auto vec=[vertical](float v){return vertical?Vec2f{0,v}:Vec2f{v,0};};
        const auto axis=[vertical](Vec2f v){return vertical?v.y:v.x;};
        AssistControlStateMachineConfig config;config.use_gamepad_intent_for_arbitration=true;
        AssistControlStateMachine machine(config);
        AssistControlStateMachineInput in;
        in.activation=AssistActivation::Engaged;in.target_authoritative=true;
        in.target_id=in.selector_target_generation=1;in.mode=ControlMode::BodyLockFollow;
        in.visual_authority=1;in.target_error_px=vec(1);
        in.manual_stick=in.filtered_manual_stick=vec(sign*.6f);
        in.manual_axis_activity=in.transfer_manual_authority=vec(1);
        in.ai_stick=vec(-sign*.2f);
        check(std::fabs(axis(machine.update(in).stick)-sign*.6f)<1e-6f,"fresh candidate did not grant departure");
        in.transfer_manual_authority={};
        // A gap, cue-only bridge, and changing the other axis cannot revoke
        // this held axis. Nor can a long absence introduce a hidden expiry.
        for(int tick=0;tick<1000;++tick) {
            in.observation_gap=tick%7==0;in.cue_continuation=tick%11==0;
            if(vertical){in.manual_stick.x=tick%2?.7f:-.7f;in.manual_axis_activity.x=1;}
            else{in.manual_stick.y=tick%2?.7f:-.7f;in.manual_axis_activity.y=1;}
            in.filtered_manual_stick=in.manual_stick;
            check(std::fabs(axis(machine.update(in).stick)-sign*.6f)<1e-6f,"missing candidate or other axis revoked held departure");
        }
        in.observation_gap=in.cue_continuation=false;
        in.manual_stick=in.filtered_manual_stick=vec(sign*.6f);in.manual_axis_activity=vec(1);
        if(ending==0){in.manual_stick=in.filtered_manual_stick={};in.manual_axis_activity={};}
        if(ending==1){in.manual_stick=in.filtered_manual_stick=vec(-sign*.6f);in.ai_stick=vec(sign*.2f);}
        if(ending==2)++in.target_id;
        if(ending==3)++in.selector_target_generation;
        if(ending==4)in.activation=AssistActivation::Off;
        if(ending==5)in.target_authoritative=false;
        if(ending==6)in.mode=ControlMode::AdsAcquire;
        if(ending==7)machine.reset();
        if(ending==8)in.manual_exit_requested=true;
        if(ending==9){in.manual_stick=in.filtered_manual_stick=vec(sign*.15f);in.manual_axis_activity={};}
        const auto ended=machine.update(in);
        if(ending==8){
            check(ended.handover_requested && std::fabs(axis(ended.stick)-sign*.6f)<1e-6f,"explicit exit lost passthrough");
            ++in.target_id;++in.selector_target_generation;
        }
        in.activation=AssistActivation::Engaged;in.target_authoritative=true;
        in.mode=ControlMode::BodyLockFollow;in.manual_exit_requested=false;
        const float current_sign=ending==1?-sign:sign;
        in.manual_stick=in.filtered_manual_stick=vec(current_sign*.6f);in.manual_axis_activity=vec(1);
        const float out=axis(machine.update(in).stick);
        check(out*current_sign>0 && std::fabs(out)<.6f-1e-5f,"ended gesture leaked departure into new ownership or direction");
        // New evidence may grant the new gesture immediately, including the
        // reversed direction. No timer or extra confirmation is allowed.
        in.transfer_manual_authority=vec(1);
        check(std::fabs(axis(machine.update(in).stick)-current_sign*.6f)<1e-6f,"new gesture had to wait for departure authority");
    }
}

// Full selector -> real adapter -> production controller -> delayed linear
// camera. Synthetic boxes are re-rendered geometrically, not game frames.
// Each episode keeps the 1575 ms target + 50 ms gap schedule. The user motion
// is prescribed (not a simulated rational player). No recoil or native game AA.
// Fixed detections isolate selector/controller ownership from camera physics.
// A single engagement repeatedly loses B for one/two Vision frames; production
// control runs at 1 kHz with its real output receipts fed back to selection.
void missing_b_execution_chain(const native_test::TestContext& context) {
    std::filesystem::create_directories(context.artifact_directory);
    std::ofstream csv(context.artifact_path("missing-b-chain.csv"));
    csv<<"seed,hz,ticks,held,misses,recoveries,generation,identity_changes\n";
    for(unsigned seed:{121126u,872903u,509111u,643027u})for(int hz:{90,144,240})
    for(int duration:{1300,8000})for(bool held:{false,true})for(int misses:{1,2}) {
        std::mt19937 rng(seed);const float sign=rng()%2?1.f:-1.f;
        auto config=incident_fixture::base_config(40,180);
        config.ai_aim.normalized_assist_parameters=true;config.ai_aim.visual_authority_enabled=false;
        config.ai_aim.aim_response_initial_scale=500;config.aim_response_curve.algorithm=AimResponseCurveAlgorithm::Linear;
        double now=100,next_capture=100;NativeGamepadController controller(config,&now);
        vision_native::VisionTargetSelector selector(640,512);selector.set_cue_identity_enabled(true);selector.set_enemy_cue_enabled(false);
        pipeline_contract::AimExecutionFeedback feedback;std::uint64_t generation=0,frame=0;
        int recoveries=0,identity_changes=0,drop_index=0,reversals=0;bool previous_missing=false;
        for(int tick=0;tick<duration;++tick) {
            now=100+tick*.001;
            // Approach is inside the existing intent band, below the strong
            // sustained-exit gesture. A real reversal ends every episode.
            const bool reversing=tick>=duration-100;
            const float manual=reversing?-sign*.6f:tick<100?0.f:tick<170?sign*.6f:held?sign*.22f:0.f;
            const auto prep=controller.begin_tick(incident_fixture::ads_input(manual));
            UserAimIntent input;input.aiming=input.independent_axes=true;input.purpose=prep.intent.right_purpose;
            const auto stick=prep.intent.filtered_right;input.strength=std::hypot(stick.x,stick.y);
            input.valid=input.has_direction=input.strength>0;
            if(input.valid)input.direction={stick.x/input.strength,-stick.y/input.strength};
            input.execution=feedback;
            if(now+1e-9>=next_capture) {
                next_capture+=1./hz;
                vision_native::DetectionBatch batch;batch.frame_width=640;batch.frame_height=512;
                batch.frame_id=++frame;batch.captured_at_ns=static_cast<std::uint64_t>(now*1e9);
                batch.detections={body(320-30*sign,256,30,100)};
                const bool missing=reversing||(tick>=200&&(drop_index++%8)<misses);
                if(tick>=100&&!missing)batch.detections.push_back(body(320+60*sign,256,30,100));
                if(held&&tick>=100)batch.detections.push_back(body(320+120*sign,256,30,100));
                std::shuffle(batch.detections.begin(),batch.detections.end(),rng);
                auto vision=selector.select(batch,input);
                if(tick>=120&&tick<200&&vision.has_target)generation=vision.selector_target_generation;
                if(reversing) {
                    check(vision.has_target&&std::abs(vision.target_x-(320-30*sign))<.001f&&
                        vision.selector_target_generation==generation+1,"missing B delayed deliberate reversal to A");
                    ++reversals;
                } else if(tick>=200) {
                    check(generation!=0,"B must be owned before dropout cycles");
                    if(missing) {if(vision.has_target)throw std::runtime_error(
                        "held approach selected another target: tick="+std::to_string(tick)+
                        " purpose="+std::to_string(static_cast<int>(prep.intent.right_purpose))+
                        " held="+std::to_string(held)+" x="+std::to_string(vision.target_x));}
                    else {
                        check(vision.has_target&&std::abs(vision.target_x-(320+60*sign))<.001f,
                            "returning B must immediately resume, not cold-acquire A or C");
                        check(vision.selector_target_generation==generation,"dropout rebuilt B selector identity");
                        if(previous_missing)++recoveries;
                    }
                    previous_missing=missing;
                }
                vision.frame_updated=true;vision.frame_id=batch.frame_id;
                vision.captured_at_ns=vision.result_at_ns=batch.captured_at_ns;
                controller.submit_vision_snapshot(runtime_app::adapt_vision_result(vision));
            }
            const auto output=controller.build_output_from_sampled_input();
            const auto& plan=controller.last_target_plan();
            feedback=runtime_app::selection_execution_feedback(plan,controller.last_output_components(),true,now,
                controller.visual_output_deadline_seconds(40));
            if(tick>=200&&!reversing&&plan.target_id) {
                identity_changes+=plan.selector_target_generation!=generation;
                check(plan.selector_target_generation==generation,"control chain restarted on returning B");
                check(output.right_x*sign>=-1e-6f,"old A reversed output during B dropout");
                check(std::hypot(plan.aim_px.x-plan.source_aim_px.x,plan.aim_px.y-plan.source_aim_px.y)<1e-4f,
                    "dropout continuity edited the anatomical point");
            }
            if(reversing&&plan.mode==ControlMode::BodyLockFollow)
                check(output.right_x*manual>=-1e-6f,"old B brake opposed sudden manual reversal");
        }
        check(recoveries>5,"chain must exercise repeated missing/returning observations");
        check(reversals>0,"chain must exercise actual manual reversal");
        csv<<seed<<','<<hz<<','<<duration<<','<<held<<','<<misses<<','<<recoveries<<','<<generation<<','<<identity_changes<<'\n';
    }
}
void moving_missing_execution_chain(const native_test::TestContext& context) {
    std::filesystem::create_directories(context.artifact_directory);
    std::ofstream csv(context.artifact_path("moving-missing-chain.csv"));
    csv<<"seed,hz,duration,reverse,misses,transfer_tick,generation\n";
    // Prescribed screen trajectories, not a closed-loop game camera. Exercise
    // production intent, selection, control and delivered execution feedback.
    for(unsigned seed:{121126u,872903u,509111u,643027u})for(int hz:{90,144,240})
    for(int duration:{1300,8000})for(bool reverse:{false,true})for(int misses:{1,2}) {
        std::mt19937 rng(seed);const float sign=rng()%2?1.f:-1.f;
        const float step_px=18.f+rng()%5, separation=110.f+rng()%21;
        auto config=incident_fixture::base_config(40,180);
        config.ai_aim.normalized_assist_parameters=true;config.ai_aim.visual_authority_enabled=false;
        config.ai_aim.aim_response_initial_scale=500;config.aim_response_curve.algorithm=AimResponseCurveAlgorithm::Linear;
        double now=100,next_capture=100;NativeGamepadController controller(config,&now);
        vision_native::VisionTargetSelector selector(640,512);selector.set_cue_identity_enabled(true);selector.set_enemy_cue_enabled(false);
        AimExecutionFeedback feedback;std::uint64_t generation=0,frame=0;
        int phase=-1,transfer_tick=-1;
        for(int tick=0;tick<duration;++tick) {
            now=100+tick*.001;
            const bool capture=now+1e-9>=next_capture;
            if(capture&&tick>=duration-120)++phase;
            const float manual=phase<0?0.f:sign*(reverse&&phase>=4?-.6f:.6f);
            const auto prep=controller.begin_tick(incident_fixture::ads_input(manual));
            UserAimIntent input;input.aiming=input.independent_axes=true;input.purpose=prep.intent.right_purpose;
            const auto stick=prep.intent.filtered_right;input.strength=std::hypot(stick.x,stick.y);
            input.valid=input.has_direction=input.strength>0;
            if(input.valid)input.direction={stick.x/input.strength,-stick.y/input.strength};
            input.execution=feedback;
            if(capture) {
                next_capture+=1./hz;
                vision_native::DetectionBatch batch;batch.frame_width=640;batch.frame_height=512;
                batch.frame_id=++frame;batch.captured_at_ns=static_cast<std::uint64_t>(now*1e9);
                const float offset=sign*(reverse?-1.f:1.f)*step_px*(3-std::clamp(phase,0,5));
                const float alternative=320+offset+sign*(reverse?-separation:separation);
                const bool missing=phase>=5-misses&&phase<=4;
                if(!missing)batch.detections.push_back(body(320+offset,256,30,100));
                if(phase>=3)batch.detections.push_back(body(alternative,256,30,100));
                std::shuffle(batch.detections.begin(),batch.detections.end(),rng);
                auto vision=selector.select(batch,input);
                if(phase<0)generation=vision.selector_target_generation;
                if(phase>=0&&phase<4) {
                    check(vision.selector_target_generation==generation,"motion caused premature transfer");
                    check(vision.has_target!=missing,"missing identity became an observed target");
                } else if(phase>=4) {
                    check(vision.has_target&&std::abs(vision.target_x-alternative)<.001f&&
                        vision.selector_target_generation==generation+1,"moving gap delayed transfer or returning B stole ownership");
                    if(phase==4) {
                        check(input.purpose!=UserAimIntentPurpose::HandoverTarget,"fixture must not bypass geometry with explicit exit");
                        transfer_tick=tick;
                    }
                }
                vision.frame_updated=true;vision.frame_id=batch.frame_id;
                vision.captured_at_ns=vision.result_at_ns=batch.captured_at_ns;
                controller.submit_vision_snapshot(runtime_app::adapt_vision_result(vision));
            }
            const auto output=controller.build_output_from_sampled_input();const auto& plan=controller.last_target_plan();
            feedback=runtime_app::selection_execution_feedback(plan,controller.last_output_components(),true,now,
                controller.visual_output_deadline_seconds(40));
            if(phase>=4) {
                check(plan.selector_target_generation==generation+1,"controller kept B after selector handover");
                check(output.right_x*manual>0&&std::fabs(output.right_x)>=std::fabs(manual)-1e-5f,
                    "old B reduced or reversed deliberate manual transfer");
                check(std::hypot(plan.aim_px.x-plan.source_aim_px.x,plan.aim_px.y-plan.source_aim_px.y)<1e-4f,
                    "motion-based departure rewrote the source aim point");
            }
        }
        check(transfer_tick>=0,"motion chain must reach missing transfer");
        csv<<seed<<','<<hz<<','<<duration<<','<<reverse<<','<<misses<<','<<transfer_tick<<','<<generation+1<<'\n';
    }
}
void transfer_plant(const native_test::TestContext& context) {
    std::filesystem::create_directories(context.artifact_directory);
    std::ofstream csv(context.artifact_path("transfer-plant.csv"));
    csv<<"seed,duration,hz,scenario,directional_selection,first_b_ms,pre_release_b_ticks,early_ai_ticks,early_effect_ticks,first_effect_ms,source_error_mean,source_error_max,controller_us,selector_us,actuator_delay_ms,first_gesture_camera_ms\n";
    // Last two seeds are independent validation inputs, not tuning fixtures.
    for(unsigned seed : {11112026u,985721u,240619u,771031u,90327u,440901u})
    for(int duration : {1300,8000}) for(int hz : {90,144,240}) for(int scenario=0;scenario<7;++scenario)
    for(bool directional : {false,true}) {
        std::mt19937 rng(seed+scenario);
        const float sign=scenario%2 ? -1.f:1.f;
        const float separation=90.f+rng()%50;
        const int latency=4+rng()%13, actuator_delay=1+rng()%12;
        auto config=incident_fixture::base_config(40,180);
        config.ai_aim.normalized_assist_parameters=true;
        config.ai_aim.visual_authority_enabled=false;
        config.ai_aim.aim_response_initial_scale=500;
        config.ai_aim.aim_response_effect_delay_ms=float(actuator_delay);
        config.aim_response_curve.algorithm=AimResponseCurveAlgorithm::Linear;
        double now=100;
        NativeGamepadController controller(config,&now);
        vision_native::VisionTargetSelector selector(640,512);
        selector.set_cue_identity_enabled(true);
        struct Pending {int due;ControllerVisionSnapshot snapshot;};
        std::deque<Pending> pending;
        std::vector<float> lag(actuator_delay);
        float camera=0,origin=0;
        double next_capture=100,sum=0,maxerror=0,controller_ns=0,selector_ns=0;
        int samples=0,first_b=-1,early=0,owned_ticks=0,early_ai=0,early_effect=0,first_effect=-1;
        std::uint64_t frame=0,b_generation=0;
        std::uint64_t first_b_generation=0;
        int first_gesture_camera_ms=-1;
        pipeline_contract::AimExecutionFeedback execution;
        for(int tick=0;tick<duration;++tick) {
            now=100+tick*.001;const int slot=tick%1625;
            if(slot==0)origin=camera;
            float manual=slot<300 ? 0.f : slot<600 ? .6f : slot<1000 ? .6f*(1000-slot)/400.f:0.f;
            if(scenario==2 && slot>=700&&slot<1000) manual=-.8f;
            if(scenario==3 && slot>=600&&slot<1200) manual=.9f;
            auto physical=incident_fixture::ads_input(sign*manual);
            const bool off=slot>=1450;
            if(off)physical.left_trigger=0;
            const auto prep=controller.begin_tick(physical);
            const auto& filtered=prep.intent.filtered_right;
            UserAimIntent input;
            input.aiming=!off;input.purpose=prep.intent.right_purpose;
            input.independent_axes=directional;
            const float magnitude=std::hypot(filtered.x,filtered.y);
            if(magnitude>0)input=direction(filtered.x,-filtered.y,prep.intent.right_purpose,directional);
            input.aiming=!off;
            if(directional)input.execution=execution;
            if(now+1e-9>=next_capture) {
                next_capture+=1./hz;
                vision_native::DetectionBatch batch;
                batch.frame_width=640;batch.frame_height=512;
                batch.frame_id=++frame;batch.captured_at_ns=static_cast<std::uint64_t>(now*1e9);
                const bool gap=slot>=1575 || (scenario==1&&slot>=720&&slot<770);
                if(!gap)for(int id=0;id<2;++id) {
                    if(scenario==5 && id==0 && slot>=300)continue;
                    const float x=320+origin+id*separation*sign-camera;
                    if(x>30&&x<610) {
                        const float noise=scenario==6 ? float(int(rng()%21)-10)*.001f : 0.f;
                        auto detection=body(x+noise,256);
                        if(scenario==4 && id==0 && slot>=300)detection.conf=.3f;
                        batch.detections.push_back(detection);
                    }
                }
                const auto start=std::chrono::steady_clock::now();
                auto vision=selector.select(batch,input);
                selector_ns+=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-start).count();
                vision.frame_updated=true;
                vision.frame_id=batch.frame_id;
                vision.captured_at_ns=batch.captured_at_ns;
                vision.result_at_ns=batch.captured_at_ns;
                pending.push_back({tick+latency,runtime_app::adapt_vision_result(vision)});
                if(vision.has_target && std::fabs((vision.target_x+camera-320)-(origin+separation*sign))<2) {
                    b_generation=vision.selector_target_generation;
                    if(first_b<0) {
                        first_b=tick;
                        first_b_generation=b_generation;
                    }
                    if(slot>=300&&slot<1000)++early;
                }
            }
            while(!pending.empty()&&pending.front().due<=tick) {
                controller.submit_vision_snapshot(pending.front().snapshot);pending.pop_front();
            }
            const auto start=std::chrono::steady_clock::now();
            const auto output=controller.build_output_from_sampled_input();
            controller_ns+=std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-start).count();
            check(incident_fixture::finite_unit(output.right_x)&&incident_fixture::finite_unit(output.right_y),"nonfinite plant output");
            const auto& plan=controller.last_target_plan();
            execution=runtime_app::selection_execution_feedback(plan,controller.last_output_components(),
                !off,now,controller.visual_output_deadline_seconds(40));
            owned_ticks+=plan.target_id!=0;
            if(plan.target_id && plan.selector_target_generation==b_generation && slot>=300 && slot<1000 &&
                std::fabs(controller.last_output_components().ai_aim_stick.x)>1e-5f && plan.aim_authority>0) {
                ++early_ai;
                if(std::fabs(output.right_x-physical.right_x)>1e-4f) {
                    ++early_effect;
                    if(first_effect<0)first_effect=tick;
                    // The linear actuator applies this exact command after a fixed FIFO delay.
                    // Attribute it to the first B identity and gesture, even in long replays.
                    if(first_gesture_camera_ms<0 && tick<1000 &&
                       first_b>=300 && first_b<=tick && b_generation==first_b_generation)
                        first_gesture_camera_ms=tick+actuator_delay;
                }
            }
            if(plan.target_id && !plan.observation_gap)
                check(std::hypot(plan.aim_px.x-plan.source_aim_px.x,plan.aim_px.y-plan.source_aim_px.y)<1e-4f,"manual changed anatomical point");
            if(off)check(output.right_x==physical.right_x&&output.right_y==physical.right_y,"Off must be exact native passthrough");
            if(controller.last_output_components().handover_requested)
                check(std::fabs(output.right_x-physical.right_x)<1e-6f,"explicit handover must be native");
            if(plan.mode==ControlMode::BodyLockFollow && std::fabs(physical.right_x)>=.3f)
                check(output.right_x*physical.right_x>=-1e-6f,"BodyLock reversed a strong transfer gesture");
            if(slot>=300&&slot<1400){const float e=std::fabs(origin+separation*sign-camera);sum+=e;maxerror=std::max(maxerror,double(e));++samples;}
            camera+=lag[tick%actuator_delay]*.5f;lag[tick%actuator_delay]=output.right_x;
        }
        check(owned_ticks>100,"plant failed to exercise target ownership");
        if(directional)check(first_b>=300&&first_b<1000&&early>0&&early_ai>0,
            "eligible B was not assisted before the user finished the transfer");
        if(directional && (scenario<2 || scenario>=4))check(first_gesture_camera_ms>=0,
            "ordinary release must deliver a camera command for the first B before manual neutral");
        csv<<seed<<','<<duration<<','<<hz<<','<<scenario<<','<<directional<<','<<first_b<<','<<early<<','<<early_ai<<','<<early_effect<<','<<first_effect<<','<<sum/std::max(1,samples)<<','<<maxerror<<','<<controller_ns/duration/1000<<','<<selector_ns/frame/1000<<','<<actuator_delay<<','<<first_gesture_camera_ms<<'\n';
    }
}
}

void register_transfer_cooperation_tests(native_test::Registry& registry) {
    registry.add_context_case("BaseEndToEnd","moving_missing_execution_chain",moving_missing_execution_chain);
    registry.add_context_case("BaseEndToEnd","missing_b_execution_chain",missing_b_execution_chain);
    registry.add_context_case("BaseVisionSelection","transfer_selection_boundaries",selection_boundaries);
    registry.add_context_case("BaseEndToEnd","transfer_arbitration_boundaries",arbitration_boundaries);
    registry.add_case("BaseEndToEnd","transfer_cooperation_lifecycle",cooperation_lifecycle);
    registry.add_context_case("BaseVisionSelection","transfer_selection_cost",selection_cost);
    registry.add_case("BaseVisionSelection","transfer_all_directions",selection_all_directions);
    registry.add_case("BaseVisionSelection","transfer_weak_boundaries",weak_transfer_boundaries);
    registry.add_case("BaseVisionSelection","eligible_pickup_confirmation",eligible_pickup_confirmation);
    registry.add_case("BaseEndToEnd","transfer_permission_boundaries",transfer_permission_boundaries);
    registry.add_case("BaseVisionSelection","full_capture_manual_range",full_capture_manual_range);
    registry.add_context_case("BaseEndToEnd","transfer_permission_cost",transfer_permission_cost);
    registry.add_context_case("BaseEndToEnd","transfer_candidate_flicker",transfer_candidate_flicker);
    registry.add_case("BaseEndToEnd","transfer_gesture_lifetime",transfer_gesture_lifetime);
    registry.add_case("BaseEndToEnd","transfer_rule_consistency",cooperation_rule_consistency);
    registry.add_context_case("BaseEndToEnd","transfer_center_noise",center_noise_brake_continuity);
    registry.add_case("BaseEndToEnd","transfer_local_release",local_brake_release_continuity);
    registry.add_context_case("BaseEndToEnd","transfer_delayed_plant",transfer_plant);
}
