#include "vision_native/target_decision_policy.h"
#include "vision_native/target_selector.h"
#include "runtime_app/selection_execution_feedback.h"
#include "test_support/native_test_registry.h"
#include <algorithm>
#include <array>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>

namespace {
using namespace vision_native;
using pipeline_contract::UserAimIntentPurpose;
#include "../../../tests/selector_execution_20261112/recorded_decisions.h"
void require(bool value,const char* message) { if(!value) throw std::runtime_error(message); }
ScoredTargetCandidate candidate(unsigned id,float x,float score=100) {
    ScoredTargetCandidate c;
    c.candidate.has_source_detection=true;c.candidate.source_detection_index=id;
    c.candidate.target_x=x;c.candidate.target_y=0;c.candidate.conf=.96f;
    c.candidate.body_box={x-10,-40,x+10,60};c.candidate.aim_region={x-10,-10,x+10,10};
    c.score=score;
    return c;
}
TargetDecisionContext context(float sign=1) {
    TargetDecisionContext c;c.has_identity=true;c.proximity_margin=10;
    c.intent.valid=c.intent.aiming=c.intent.has_direction=c.intent.independent_axes=true;
    c.intent.direction={sign,0};c.intent.strength=.6f;c.intent.purpose=UserAimIntentPurpose::CorrectCurrentTarget;
    return c;
}
void decision_boundaries() {
    for(float sign:{-1.f,1.f}) {
        auto ctx=context(sign);auto a=candidate(0,-40*sign),b=candidate(1,80*sign);
        ctx.retained_target=&a.candidate;
        b.intent_applied=true;b.intent_score=420;
        TargetDecisionPolicy policy(ctx);
        policy.consider(a,{true,true,0});policy.consider(b,{false,true,0});
        const auto ranked=policy.rank();
        require(ranked.chosen && ranked.chosen->candidate.source_detection_index==1 &&
            ranked.reason==TargetDecisionReason::ManualTransfer,"outward gesture must nominate B immediately");
        const auto transfer=policy.transition(a.candidate,true,false,true);
        require(transfer.action==TargetDecisionAction::Switch,"qualified transfer must switch");
        require(policy.transition(a.candidate,true,false,false).reason==TargetDecisionReason::UnalignedChallenger,
            "unrelated winner cannot steal target");
        auto centered=a;centered.candidate.aim_region={-10,-10,10,10};
        require(policy.transition(centered.candidate,true,false,true).reason==TargetDecisionReason::CurrentTargetCorrection,
            "in-body correction must retain A");
        require(policy.transition(a.candidate,false,false,true).action==TargetDecisionAction::Switch,
            "missing A must allow the same aligned manual replacement");
        ctx.intent.purpose=UserAimIntentPurpose::HandoverTarget;
        require(TargetDecisionPolicy(ctx).transition(a.candidate,false,false,true).action==TargetDecisionAction::Switch,
            "explicit exit must allow direct replacement");
        ctx.has_identity=false;
        require(TargetDecisionPolicy(ctx).transition(a.candidate,false,false,false).action==TargetDecisionAction::Acquire,
            "cold acquisition must remain available");
        TargetDecisionPolicy outside(context(sign));
        outside.consider(b,{false,false,0});
        require(!outside.rank().chosen,"outside candidate must not gain AI ownership");
        outside.use_weak_active(a);
        require(outside.rank().reason==TargetDecisionReason::WeakContinuation && !outside.rank().single_eligible_candidate,
            "weak continuation cannot become immediate new acquisition");
        auto ambiguous=context(sign);ambiguous.predict_association=true;
        TargetDecisionPolicy ambiguity(ambiguous);
        ambiguity.consider(a,{true,true,5});ambiguity.consider(b,{true,true,5});
        require(ambiguity.rank().reason==TargetDecisionReason::AmbiguousAssociation && !ambiguity.rank().chosen,
            "equal identity evidence must not elect an arbitrary identity");
    }
}
void reacquisition_keeps_manual_direction() {
    // QQNT 2026-11-12, approximately 27.927..28.047 s: held X=-.451,
    // new_acquisition repeatedly chose right before manual_transfer chose left.
    // Geometry is reduced to the directional invariant, not synthetic video pixels.
    for(float sign:{-1.f,1.f}) for(bool identity:{false,true}) {
        auto ctx=context(sign);ctx.has_identity=identity;
        auto wrong=candidate(0,-37*sign),wanted=candidate(1,65*sign);
        ctx.retained_target=identity?&wrong.candidate:nullptr;
        wanted.intent_applied=true;wanted.intent_score=315;
        TargetDecisionPolicy policy(ctx);
        policy.consider(wrong,{false,true,0});policy.consider(wanted,{false,true,0});
        const auto ranked=policy.rank();
        require(ranked.chosen && ranked.chosen->candidate.source_detection_index==1,
            "held manual direction must survive missing/reacquired identity");
        const auto transition=policy.transition({},false,false,true);
        require(transition.action==(identity?TargetDecisionAction::Switch:TargetDecisionAction::Acquire),
            "missing current target must not veto an aligned manual replacement");
    }
}
void execution_feedback_boundaries() {
    for(float sign:{-1.f,1.f}) {
        auto ctx=context(sign);ctx.has_identity=false;ctx.intent.valid=false;
        ctx.executing=true;ctx.tracking_radius=80;
        ctx.intent.execution.source_point_px={60*sign,0};
        auto a=candidate(0,60*sign),b=candidate(1,-20*sign);
        TargetDecisionPolicy policy(ctx);policy.consider(a,{false,true,0});policy.consider(b,{false,true,0});
        require(policy.rank().chosen->candidate.source_detection_index==0,
            "executed pursuit must not flip to the closer opposite person on reacquisition");
        ctx.intent.valid=true;ctx.intent.direction={-sign,0};b.intent_applied=true;b.intent_score=420;
        TargetDecisionPolicy manual(ctx);manual.consider(a,{false,true,0});manual.consider(b,{false,true,0});
        require(manual.rank().chosen->candidate.source_detection_index==1,
            "manual reversal must immediately override execution continuity");
        ctx.intent.valid=false;ctx.executing=false;
        TargetDecisionPolicy expired(ctx);expired.consider(a,{false,true,0});expired.consider(b,{false,true,0});
        require(expired.rank().chosen->candidate.source_detection_index==1,"inactive feedback cannot bias selection");
        ctx.executing=true;
        TargetDecisionPolicy outside(ctx);outside.consider(a,{false,false,0});outside.consider(b,{false,true,0});
        require(outside.rank().chosen->candidate.source_detection_index==1,"execution cannot extend pickup range");
        TargetDecisionPolicy empty(ctx);require(!empty.rank().chosen,"feedback cannot invent an absent target");
    }
}
void randomized_decisions(const native_test::TestContext& output) {
    std::filesystem::create_directories(output.artifact_directory);
    std::ofstream csv(output.artifact_path("decision-policy.csv"));
    csv<<"seed,frames,manual_switches,retained,released\n";
    // Independent hold, leave, reversal, candidate dropout and lifecycle
    // inputs. This checks policy contracts, not a second policy implementation.
    for(unsigned seed:{12112026u,932711u,774103u,440901u})for(int frames:{1300,8000}) {
        std::mt19937 rng(seed);int switched=0,kept=0,released=0;
        for(int frame=0;frame<frames;++frame) {
            const float sign=rng()%2?1.f:-1.f;
            auto ctx=context(sign);
            const bool in_body=rng()%3==0, missing=rng()%7==0, alternative=rng()%3!=0;
            auto a=candidate(0,(in_body?0.f:-40.f)*sign);
            ctx.retained_target=&a.candidate;
            auto b=candidate(1,(70+float(rng()%20))*sign);
            auto c=candidate(2,(140+float(rng()%20))*sign);
            b.intent_applied=c.intent_applied=true;b.intent_score=c.intent_score=420;
            std::array<int,3> order{0,1,2};std::shuffle(order.begin(),order.end(),rng);
            TargetDecisionPolicy policy(ctx);
            for(int id:order) {
                if(id==0 && !missing) policy.consider(a,{true,true,0});
                if(id==1 && alternative) policy.consider(b,{false,true,0});
                if(id==2) policy.consider(c,{false,true,0});
            }
            const auto ranked=policy.rank();
            require(ranked.chosen.has_value(),"visible alternatives vanished");
            const auto decision=policy.transition(a.candidate,!missing,
                ranked.chosen->candidate.source_detection_index==0,ranked.chosen->intent_applied);
            if(missing) {
                require(decision.action==(in_body?TargetDecisionAction::Release:TargetDecisionAction::Switch),
                    "missing pixels must preserve the retained geometry's transfer permission");
                if(in_body)++released;else ++switched;
            }
            else if(in_body) {require(decision.action==TargetDecisionAction::Keep,"center correction stole identity");++kept;}
            else {
                require(decision.action==TargetDecisionAction::Switch &&
                    ranked.chosen->candidate.source_detection_index==(alternative?1u:2u),"directional candidate selection disagreed with user motion");
                ++switched;
            }
        }
        csv<<seed<<','<<frames<<','<<switched<<','<<kept<<','<<released<<'\n';
    }
}
void production_decision_reasons() {
    for(bool fusion:{false,true}) {
        VisionTargetSelector selector(640,512);selector.set_cue_identity_enabled(fusion);
        DetectionBatch batch;batch.frame_width=640;batch.frame_height=512;batch.captured_at_ns=1'000'000'000;
        const auto box=[](float x){Detection d;d.x1=x-25;d.x2=x+25;d.y1=200;d.y2=340;d.conf=.96f;return d;};
        batch.detections={box(280)};
        auto acquired=selector.select(batch);
        require(acquired.has_target && std::string(acquired.selection_diagnostics.transition_action)=="acquire",
            "production acquisition did not consume decision policy");
        batch.captured_at_ns+=10'000'000;
        auto keep=selector.select(batch);
        require(keep.has_target && std::string(keep.selection_diagnostics.transition_action)=="keep",
            "production identity retention did not consume decision policy");
        // Full detection list exceeds the bounded diagnostics buffer. The
        // final alternative must still be evaluated by the production policy.
        batch.detections={box(280)};
        for(int i=0;i<12;++i){auto d=box(450+i);d.is_friendly=true;batch.detections.push_back(d);}
        batch.detections.push_back(box(385));batch.captured_at_ns+=10'000'000;
        auto transfer=selector.select(batch,context().intent);
        require(transfer.has_target && transfer.selected_detection_index==13 &&
            transfer.selection_diagnostics.count<batch.detections.size() &&
            std::string(transfer.selection_diagnostics.transition_action)=="switch" &&
            std::string(transfer.selection_diagnostics.transition_reason)=="manual_transfer",
            "runtime transfer bypassed policy or truncated its candidates");
    }
}
void execution_receipt_and_selector_scope() {
    pipeline_contract::TargetPlan plan;plan.target_id=7;plan.selector_target_generation=1;
    plan.mode=pipeline_contract::ControlMode::BodyLockFollow;plan.source_aim_px={380,256};
    controller_native::NativeControllerOutputComponents output;output.ai_correction_stick={.3f,0};
    auto receipt=runtime_app::selection_execution_feedback(plan,output,true,1.005,1.04);
    require(receipt.selector_generation==1,"delivered assistance supplies execution feedback");
    output.ai_correction_stick={-.3f,0};
    require(runtime_app::selection_execution_feedback(plan,output,true,1.005,1.04).source_point_px.x==380,
        "same-target reverse braking cannot reverse selection intent");
    for(int invalid=0;invalid<5;++invalid) {
        auto p=plan;auto o=output;
        if(invalid==2)p.manual_exit_requested=true;
        if(invalid==3)p.mode=pipeline_contract::ControlMode::Manual;
        if(invalid==4)o.ai_correction_stick={};
        require(runtime_app::selection_execution_feedback(p,o,invalid!=0,invalid==1?1.05:1.005,1.04).selector_generation==0,
            "unsent/expired/manual-only/exited assistance cannot supply feedback");
    }
    // Seed then end the selector's existing identity lifetime. Feedback may
    // rank current detections, but must neither resurrect a box nor a generation.
    for(int feedback:{0,1,2,3}) {
        VisionTargetSelector selector(640,512);selector.set_cue_identity_enabled(true);
        DetectionBatch batch;batch.frame_width=640;batch.frame_height=512;batch.captured_at_ns=1'000'000'000;
        const auto box=[](float x){Detection d;d.x1=x-15;d.x2=x+15;d.y1=216;d.y2=316;d.conf=.96f;return d;};
        batch.detections={box(380)};auto initial=selector.select(batch);
        require(initial.has_target,"seed person must acquire");
        // Expire selector identity with actual empty captures. No output is
        // synthesized by the test during the gap.
        batch.detections.clear();
        for(int i=0;i<20;++i){batch.captured_at_ns+=10'000'000;require(!selector.select(batch).has_target,"feedback cannot fill a visual gap");}
        pipeline_contract::UserAimIntent intent;intent.aiming=intent.independent_axes=true;
        intent.execution={initial.selector_target_generation,{380,256},1.30};
        if(feedback==0)intent.execution={};
        if(feedback==2)++intent.execution.selector_generation;
        if(feedback==3)intent.execution.valid_until_seconds=1.1;
        batch.detections={box(300),box(380)};
        bool acquired=false;
        for(int i=0;i<3;++i){batch.captured_at_ns+=10'000'000;auto r=selector.select(batch,intent);
            if(r.has_target){require((r.target_x>320)==(feedback==1),"selector must reject stale/wrong-generation execution");acquired=true;break;}}
        require(acquired,"feedback validation cannot disable valid visible acquisition");
    }
}
void recorded_reacquisition_oscillation(const native_test::TestContext& output) {
    std::filesystem::create_directories(output.artifact_directory);
    std::ofstream csv(output.artifact_path("recorded-decisions.csv"));
    csv<<"frame,video_s,manual_x,chosen_x,reason\n";
    int directional_frames=0,opposite_only=0;
    for(const auto& frame:recorded_decisions) {
        TargetDecisionContext ctx;ctx.center_x=320;ctx.center_y=256;ctx.proximity_margin=10;
        ctx.has_identity=frame.identity;ctx.intent=context(-1).intent;
        auto retained=candidate(0,frame.previous_x).candidate;
        retained.target_y=frame.previous_y;
        retained.aim_region={frame.previous_x-10,frame.previous_y-10,frame.previous_x+10,frame.previous_y+10};
        ctx.retained_target=frame.identity?&retained:nullptr;
        ctx.intent.strength=std::hypot(frame.manual_x,frame.manual_y);
        ctx.intent.direction={frame.manual_x/ctx.intent.strength,frame.manual_y/ctx.intent.strength};
        TargetDecisionPolicy policy(ctx);bool active=false,aligned=false,eligible=false;
        for(unsigned i=0;i<frame.boxes.size();++i) {
            const auto& box=frame.boxes[i];if(!box.eligible)continue;
            auto c=candidate(i,(box.x1+box.x2)*.5f,box.confidence*400);
            c.candidate.target_y=box.y1+(box.y2-box.y1)*.35f;
            c.candidate.body_box={box.x1,box.y1,box.x2,box.y2};
            c.candidate.aim_region={box.x1,c.candidate.target_y-10,box.x2,c.candidate.target_y+10};
            const float dx=c.candidate.target_x-320,dy=c.candidate.target_y-256;
            const float distance=std::hypot(dx,dy);
            c.intent_score=distance>0?std::max(0.f,(dx*ctx.intent.direction.x+dy*ctx.intent.direction.y)/distance)*ctx.intent.strength*700:0;
            c.intent_applied=c.intent_score>0;
            policy.consider(c,{box.active,true,0});active|=box.active;aligned|=c.intent_applied;eligible=true;
        }
        const auto ranked=policy.rank();
        if(!active&&eligible) {
            ++directional_frames;
            const auto decision=ranked.chosen ? policy.transition({},false,false,ranked.chosen->intent_applied) :
                TargetTransitionDecision{TargetDecisionAction::Release,TargetDecisionReason::MissingCurrentTarget};
            if(decision.action!=TargetDecisionAction::Release)
                require(ranked.chosen&&ranked.chosen->intent_applied,"recorded reacquisition opposed held input");
            if(!aligned){++opposite_only;require(decision.action==TargetDecisionAction::Release,
                "recorded single opposite candidate stole reacquisition");}
        }
        csv<<frame.id<<','<<frame.seconds<<','<<frame.manual_x<<','<<(ranked.chosen?ranked.chosen->candidate.target_x:-1)<<','<<target_decision_reason_name(ranked.reason)<<'\n';
    }
    require(directional_frames>10&&opposite_only>0,"recording fixture must exercise aligned misses and opposite-only frames");
    // Replay the same boxes sequentially through the production selector too.
    // This lets identity evolve under the fix instead of reusing the recording's
    // old active-match decisions. Cue pixels are deliberately absent here;
    // image-based cue disable/friendly tests cover that separate boundary.
    VisionTargetSelector selector(640,512,150,true,.35f,.65f);
    selector.set_cue_identity_enabled(true);selector.set_enemy_cue_enabled(false);
    int acquired=0;double selector_us=0;
    std::ofstream timeline(output.artifact_path("recorded-selector.csv"));
    timeline<<"frame,video_s,target,x,generation,reason,us\n";
    for(const auto& frame:recorded_decisions) {
        DetectionBatch batch;batch.frame_width=640;batch.frame_height=512;batch.frame_id=frame.id;
        batch.captured_at_ns=static_cast<std::uint64_t>((100+frame.seconds)*1e9);
        for(const auto& box:frame.boxes){Detection d;d.x1=box.x1;d.y1=box.y1;d.x2=box.x2;d.y2=box.y2;d.conf=box.confidence;batch.detections.push_back(d);}
        auto input=context(-1).intent;input.strength=std::hypot(frame.manual_x,frame.manual_y);
        input.direction={frame.manual_x/input.strength,frame.manual_y/input.strength};
        const auto start=std::chrono::steady_clock::now();
        const auto r=selector.select(batch,input);
        const auto us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();selector_us+=us;
        if(r.has_target){++acquired;require(r.target_x<320,"sequential recording replay acquired the opposite person");}
        timeline<<frame.id<<','<<frame.seconds<<','<<r.has_target<<','<<r.target_x<<','<<r.selector_target_generation<<','<<r.selection_diagnostics.ranking_reason<<','<<us<<'\n';
    }
    require(acquired>0,"recording replay cannot pass by disabling all acquisition");
    std::ofstream perf(output.artifact_path("recorded-selector-cost.csv"));
    perf<<"frames,acquired,mean_us\n"<<recorded_decisions.size()<<','<<acquired<<','<<selector_us/recorded_decisions.size()<<'\n';
}
void randomized_execution_manual_priority(const native_test::TestContext& output) {
    std::filesystem::create_directories(output.artifact_directory);
    std::ofstream csv(output.artifact_path("execution-randomized.csv"));csv<<"seed,frames,manual,execution,missing\n";
    for(unsigned seed:{121226u,872903u,509111u,643027u})for(int frames:{300,12000}) {
        std::mt19937 rng(seed);int manual=0,execution=0,missing=0;
        for(int tick=0;tick<frames;++tick) {
            const float sign=rng()%2?1.f:-1.f;auto ctx=context(sign);ctx.has_identity=false;
            ctx.executing=true;ctx.tracking_radius=80;ctx.intent.execution.source_point_px={-60*sign,0};
            const bool held=rng()%3!=0,present=rng()%4!=0;
            ctx.intent.valid=held;
            auto a=candidate(0,-60*sign),b=candidate(1,(70+float(rng()%30))*sign);
            b.intent_applied=held;b.intent_score=held?420:0;
            TargetDecisionPolicy policy(ctx);
            if(rng()%2){policy.consider(a,{false,true,0});if(present)policy.consider(b,{false,true,0});}
            else {if(present)policy.consider(b,{false,true,0});policy.consider(a,{false,true,0});}
            auto result=policy.rank();
            if(!held){require(result.chosen&&result.chosen->candidate.source_detection_index==0,"execution continuity oscillated");++execution;}
            else if(present){require(result.chosen&&result.chosen->candidate.source_detection_index==1,"execution blocked manual transfer/reversal");++manual;}
            else {require(!result.chosen,"flickering replacement reacquired opposite target");++missing;}
        }
        csv<<seed<<','<<frames<<','<<manual<<','<<execution<<','<<missing<<'\n';
    }
}
Detection review_body(float x,float width=30) {
    Detection d;d.x1=x-width*.5f;d.x2=x+width*.5f;d.y1=216;d.y2=316;d.conf=.96f;return d;
}
void missing_b_preserves_ownership(bool c_ahead) {
    for(float sign:{-1.f,1.f})for(int misses:{1,2})for(bool feedback:{false,true}) {
        VisionTargetSelector selector(640,512);selector.set_cue_identity_enabled(true);selector.set_enemy_cue_enabled(false);
        DetectionBatch batch;batch.frame_width=640;batch.frame_height=512;batch.captured_at_ns=1'000'000'000;
        const float ax=320-30*sign,bx=320+60*sign,cx=320+120*sign;
        batch.detections={review_body(ax)};selector.select(batch);
        auto input=context(sign).intent;
        batch.captured_at_ns+=5'000'000;batch.detections.push_back(review_body(bx));
        if(c_ahead)batch.detections.push_back(review_body(cx));
        const auto selected=selector.select(batch,input);
        require(selected.has_target&&std::abs(selected.target_x-bx)<.001f,"fixture must transfer from A to B");
        if(!c_ahead)input.valid=false;
        if(feedback)input.execution={selected.selector_target_generation,{bx,256},1.04};
        for(int cycle=0;cycle<5;++cycle) {
            for(int frame=0;frame<misses;++frame) {
                batch.captured_at_ns+=5'000'000;batch.detections={review_body(ax)};
                if(c_ahead)batch.detections.push_back(review_body(cx));
                require(!selector.select(batch,input).has_target,"B dropout cannot imply a transfer to C");
            }
            batch.captured_at_ns+=5'000'000;batch.detections={review_body(ax),review_body(bx)};
            if(c_ahead)batch.detections.push_back(review_body(cx));
            const auto returned=selector.select(batch,input);
            require(returned.has_target&&std::abs(returned.target_x-bx)<.001f&&
                returned.selector_target_generation==selected.selector_target_generation,
                "one/two-frame B dropout must resume B immediately without rebuilding identity");
        }
        batch.captured_at_ns+=5'000'000;batch.detections={review_body(ax),review_body(cx)};
        input=context(-sign).intent;
        auto reversed=selector.select(batch,input);
        require(reversed.has_target&&std::abs(reversed.target_x-ax)<.001f,
            "missing B cannot delay sudden reversal toward A");
    }
}
void continuous_abc_with_missing_transfer() {
    for(float sign:{-1.f,1.f})for(bool missing_at_transfer:{false,true}) {
        VisionTargetSelector selector(640,512);selector.set_cue_identity_enabled(true);selector.set_enemy_cue_enabled(false);
        DetectionBatch batch;batch.frame_width=640;batch.frame_height=512;batch.captured_at_ns=1'000'000'000;
        const auto x=[sign](float offset){return 320+offset*sign;};
        batch.detections={review_body(x(-40))};const auto a=selector.select(batch);
        auto input=context(sign).intent;input.execution={a.selector_target_generation,{a.target_x,a.target_y},1.2};
        batch.captured_at_ns+=5'000'000;
        batch.detections={review_body(x(-40)),review_body(x(50)),review_body(x(110))};
        const auto b=selector.select(batch,input);
        require(b.has_target&&std::abs(b.target_x-x(50))<.001f&&b.selector_target_generation==a.selector_target_generation+1,
            "A must yield immediately to B despite old execution feedback");
        if(missing_at_transfer) {
            // Explicit exit can skip a missing B immediately even though its
            // retained point is still ahead; never wait for the gap deadline.
            batch.captured_at_ns+=5'000'000;batch.detections={review_body(x(-40)),review_body(x(110))};
            input.purpose=UserAimIntentPurpose::HandoverTarget;
            const auto c=selector.select(batch,input);
            require(c.has_target&&std::abs(c.target_x-x(110))<.001f&&c.selector_target_generation==b.selector_target_generation+1,
                "retained B geometry vetoed explicit transfer to C");
        } else {
            // Current boxes translate with a prescribed camera movement; this
            // is a deterministic selector trajectory, not game physics.
            VisionResult c;
            for(int pan=10;pan<=90;pan+=10) {
                batch.captured_at_ns+=5'000'000;
                batch.detections={review_body(x(-40-pan)),review_body(x(50-pan)),review_body(x(110-pan))};
                c=selector.select(batch,input);
                require(c.has_target,"continuous A/B/C observations cannot stall a qualified transfer");
                require(c.selector_target_generation==b.selector_target_generation||
                    c.selector_target_generation==b.selector_target_generation+1,"continuous transfer oscillated identities");
            }
            require(std::abs(c.target_x-x(20))<.001f&&c.selector_target_generation==b.selector_target_generation+1,
                "passing B must permit C without the old feedback retaining B");
        }
    }
}
void moving_missing_transfer(bool reverse) {
    for(float sign:{-1.f,1.f})for(int hz:{90,144,240})for(int misses:{1,2})for(bool feedback:{false,true}) {
        VisionTargetSelector selector(640,512);selector.set_cue_identity_enabled(true);selector.set_enemy_cue_enabled(false);
        DetectionBatch batch;batch.frame_width=640;batch.frame_height=512;batch.captured_at_ns=1'000'000'000;
        const auto x=[sign](float offset){return 320+sign*offset;};
        batch.detections={review_body(x(reverse?-60:60))};const auto initial=selector.select(batch);
        require(initial.has_target,"motion fixture must own B");
        auto input=context(sign).intent;
        if(feedback)input.execution={initial.selector_target_generation,{initial.target_x,initial.target_y},1.2};
        for(int frame=1;frame<=6;++frame) {
            batch.captured_at_ns+=1'000'000'000ull/hz;
            const float offset=(reverse?-1.f:1.f)*(60-20*std::min(frame,5));
            const bool missing=frame>=5-misses&&frame<=4;
            batch.detections.clear();
            if(!missing)batch.detections.push_back(review_body(x(offset)));
            if(!reverse||frame>=3)batch.detections.push_back(review_body(x(offset+(reverse?-120:120))));
            if(reverse&&frame>=4)input.direction.x=-sign;
            const auto result=selector.select(batch,input);
            if(frame<4) {
                require(result.selector_target_generation==initial.selector_target_generation,
                    "motion estimate must not switch before leaving B");
                require(result.has_target!=missing,"missing geometry is not a selectable observation");
            } else {
                require(result.has_target&&std::abs(result.target_x-x(offset+(reverse?-120:120)))<.001f&&
                    result.selector_target_generation==initial.selector_target_generation+1,
                    "retained B position delayed moving transfer or recaptured B on return");
            }
        }
    }
}
void missing_motion_scope() {
    for(float sign:{-1.f,1.f}) {
        auto ctx=context(sign);const auto retained=candidate(0,20*sign);
        ctx.retained_target=&retained.candidate;ctx.association_motion_px={-40*sign,0};
        const TargetDecisionPolicy policy(ctx);
        require(policy.transition({},false,false,true).action==TargetDecisionAction::Switch,
            "missing geometry must use current motion for departure");
        require(policy.transition(retained.candidate,true,false,true).action==TargetDecisionAction::Keep,
            "prediction must not override a current observation");
        require(policy.transition({},false,false,false).action==TargetDecisionAction::Release,
            "motion cannot grant an unaligned replacement");
        for(bool moving:{false,true})for(bool expired:{false,true}) {
            VisionTargetSelector selector(640,512);selector.set_cue_identity_enabled(true);selector.set_enemy_cue_enabled(false);
            DetectionBatch b;b.frame_width=640;b.frame_height=512;b.captured_at_ns=1'000'000'000;
            b.detections={review_body(320+(moving?40:20)*sign)};selector.select(b);
            b.captured_at_ns+=5'000'000;b.detections={review_body(320+20*sign)};const auto last=selector.select(b);
            b.captured_at_ns+=expired?45'000'000:10'000'000;
            b.detections={review_body(320+100*sign)};
            const auto result=selector.select(b,context(sign).intent);
            require(result.has_target==(moving&&!expired),"missing motion must obey its existing validity window");
            if(!result.has_target)require(result.selector_target_generation==last.selector_target_generation,
                "unusable motion must not destroy the retained identity");
        }
    }
}
void rejected_direction_uses_existing_exit(const native_test::TestContext& output) {
    std::filesystem::create_directories(output.artifact_directory);
    std::ofstream csv(output.artifact_path("rejected-direction-exit.csv"));
    csv<<"seed,hz,missing_frames,ending,selected,generation\n";
    for(unsigned seed:{121126u,872903u,509111u,643027u})for(int hz:{90,144,240})
    for(int frames:{1,2,100,800})for(int ending=0;ending<3;++ending) {
        std::mt19937 rng(seed);const float sign=rng()%2?1.f:-1.f;
        const float ax=320-80*sign,bx=320+80*sign;
        VisionTargetSelector selector(640,512);selector.set_cue_identity_enabled(true);selector.set_enemy_cue_enabled(false);
        VisionTargetSelector missing_only(640,512);missing_only.set_cue_identity_enabled(true);missing_only.set_enemy_cue_enabled(false);
        DetectionBatch batch;batch.frame_width=640;batch.frame_height=512;batch.captured_at_ns=1'000'000'000;
        batch.detections={review_body(ax)};const auto initial=selector.select(batch);
        missing_only.select(batch);
        require(initial.has_target,"exit fixture must first own A");
        auto input=context(-sign).intent;
        // A genuine old execution receipt must not renew itself during misses.
        input.execution={initial.selector_target_generation,{ax,256},1.04};
        for(int i=0;i<frames;++i) {
            batch.captured_at_ns+=1'000'000'000/hz;
            batch.detections={review_body(bx+(int(rng()%7)-3)*.1f)};
            const auto rejected=selector.select(batch,input);
            auto empty=batch;empty.detections.clear();const auto missing=missing_only.select(empty,input);
            require(!rejected.has_target,"opposite-only frame must not steal acquisition");
            require(rejected.selection_diagnostics.previous_target_x==missing.selection_diagnostics.previous_target_x,
                "direction rejection must use exactly the ordinary missing-person identity lifetime");
        }
        batch.captured_at_ns+=1'000'000'000/hz;
        batch.detections={review_body(ending==2?ax:bx)};
        if(ending==0)input.valid=false; // Release after missing A; normal acquisition resumes.
        if(ending==1)input=context(sign).intent; // Sudden reversal toward B.
        const auto result=selector.select(batch,input);
        if(frames>2 || ending!=0) {
            require(result.has_target,"old identity delayed release/reversal acquisition after rejection");
            require(result.selector_target_generation==initial.selector_target_generation+(frames<=2&&ending==2?0:1),
                "short miss must preserve A; sustained miss must retire A through the existing lifecycle");
        } else require(!result.has_target,"short rejection must preserve the existing replacement lifecycle");
        csv<<seed<<','<<hz<<','<<frames<<','<<ending<<','<<result.has_target<<','<<result.selector_target_generation<<'\n';
    }
}
void ambiguity_yields_to_qualified_transfer(const native_test::TestContext& output) {
    std::filesystem::create_directories(output.artifact_directory);
    std::ofstream csv(output.artifact_path("ambiguous-manual-transfer.csv"));
    csv<<"seed,variant,selected,reason\n";
    for(unsigned seed:{121126u,872903u,509111u,643027u})for(int repeat=0;repeat<80;++repeat)
    for(int variant=0;variant<6;++variant) {
        std::mt19937 rng(seed+repeat);const float sign=rng()%2?1.f:-1.f;
        VisionTargetSelector selector(640,512);selector.set_cue_identity_enabled(true);selector.set_enemy_cue_enabled(false);
        DetectionBatch batch;batch.frame_width=640;batch.frame_height=512;batch.captured_at_ns=1'000'000'000;
        const float ax=320-60*sign,bx=320+80*sign;
        batch.detections={review_body(ax,80)};const auto initial=selector.select(batch);
        batch.captured_at_ns+=10'000'000;selector.select(batch);
        // Two disjoint current boxes equally match the old wider A. B is
        // independently visible and does not belong to that ambiguous pair.
        batch.detections={review_body(ax-25,40),review_body(ax+25,40)};
        if(variant!=2)batch.detections.push_back(review_body(variant==5?320+300*sign:bx));
        std::shuffle(batch.detections.begin(),batch.detections.end(),rng);
        auto input=context(sign).intent;
        input.execution={initial.selector_target_generation,{ax,256},1.04};
        if(variant==1)input.purpose=UserAimIntentPurpose::HandoverTarget;
        if(variant==3)input.valid=false;
        if(variant==4)input.direction={-sign,0};
        batch.captured_at_ns+=10'000'000;
        const auto result=selector.select(batch,input);
        if(variant<2) {
            require(result.has_target&&std::abs(result.target_x-bx)<.001f,
                "old association ambiguity vetoed a qualified transfer to independent B");
            require(result.selector_target_generation==initial.selector_target_generation+1,
                "manual transfer must commit B as a new identity");
        } else require(!result.has_target,"no aligned eligible B must not turn ambiguity into an arbitrary choice");
        csv<<seed<<','<<variant<<','<<result.has_target<<','<<result.selection_diagnostics.ranking_reason<<'\n';
    }
}
}
void register_target_decision_policy_tests(native_test::Registry& registry) {
    registry.add_case("BaseVisionSelection","missing_motion_scope",missing_motion_scope);
    registry.add_case("BaseVisionSelection","moving_missing_b_forward",[]{moving_missing_transfer(false);});
    registry.add_case("BaseVisionSelection","moving_missing_b_reversal",[]{moving_missing_transfer(true);});
    registry.add_case("BaseVisionSelection","continuous_abc_with_missing_transfer",continuous_abc_with_missing_transfer);
    registry.add_case("BaseVisionSelection","missing_b_preserves_neutral_identity",[]{missing_b_preserves_ownership(false);});
    registry.add_case("BaseVisionSelection","missing_b_does_not_imply_c_transfer",[]{missing_b_preserves_ownership(true);});
    registry.add_context_case("BaseVisionSelection","rejected_direction_uses_existing_exit",rejected_direction_uses_existing_exit);
    registry.add_context_case("BaseVisionSelection","ambiguity_yields_to_qualified_transfer",ambiguity_yields_to_qualified_transfer);
    registry.add_context_case("BaseVisionSelection","recorded_reacquisition_oscillation",recorded_reacquisition_oscillation);
    registry.add_context_case("BaseVisionSelection","randomized_execution_manual_priority",randomized_execution_manual_priority);
    registry.add_case("BaseVisionSelection","execution_receipt_and_selector_scope",execution_receipt_and_selector_scope);
    registry.add_case("BaseVisionSelection","reacquisition_keeps_manual_direction",reacquisition_keeps_manual_direction);
    registry.add_case("BaseVisionSelection","execution_feedback_boundaries",execution_feedback_boundaries);
    registry.add_case("BaseVisionSelection","decision_policy_boundaries",decision_boundaries);
    registry.add_context_case("BaseVisionSelection","decision_policy_randomized",randomized_decisions);
    registry.add_case("BaseVisionSelection","decision_policy_production_reasons",production_decision_reasons);
}
