#include "vision_native/target_selector.h"
#include "test_support/native_test_registry.h"
#include <algorithm>
#include <cmath>
#include <random>
#include <stdexcept>
#ifndef PERSON_CUE_AUTHORITY_BASELINE
#include "vision_native/person_cue_evidence.h"
#endif
#ifndef PERSON_CUE_AUTHORITY_STANDALONE
#include "controller_native/incident_fixture_support.h"
#include "runtime_app/vision_controller_adapter.h"
#endif
namespace {
using namespace vision_native;
void check(bool value,const char* why){if(!value)throw std::runtime_error(why);}
struct Scene {
 VisionTargetSelector selector;
 DetectionBatch batch;
 std::vector<unsigned char> pixels=std::vector<unsigned char>(640*512*4);
 explicit Scene(float ratio=.35f):selector(640,512,190,true,ratio,.65f) {
  selector.set_cue_identity_enabled(true);batch.captured_at_ns=1000000000;
 }
 void next(int cx,int cy) {
  ++batch.frame_id;batch.captured_at_ns+=10000000;batch.detections.clear();std::fill(pixels.begin(),pixels.end(),0);
  marker(cx,cy);
 }
 void marker(int cx,int cy) {
  for(int y=-5;y<=5;++y)for(int x=-5;x<=5;++x)if(x*x+y*y>=9&&x*x+y*y<=25) {
   auto* p=&pixels[((cy+y)*640+cx+x)*4];p[0]=p[2]=255;
  }
 }
 void body(float x,float y,float width=50,float height=100,float confidence=.95f) {
  Detection d;d.x1=x-width/2;d.x2=x+width/2;d.y1=y;d.y2=y+height;d.conf=confidence;
  batch.detections.push_back(d);
 }
 VisionResult run() {
  auto r=selector.select_with_frame(batch,{pixels.data(),640,512,2560,0,0,640,512,PixelFormat::BGRA8});
  r.frame_id=batch.frame_id;r.frame_updated=true;r.captured_at_ns=r.result_at_ns=batch.captured_at_ns;return r;
 }
};
void continuous_person_outvotes_drifting_cue() {
 for(float ratio:{.25f,.35f})for(float confidence:{.5f,.95f})
 for(unsigned seed:{91109u,75103u,52837u,102049u})for(int frames:{40,600}) {
  Scene s(ratio);std::mt19937 rng(seed);const int x=290+int(rng()%50),y=185+int(rng()%25);
  std::uint64_t generation=0;
  for(int tick=0;tick<frames;++tick) {
   s.next(x,y-15+std::min(65,tick*2));s.body(x,y,50,100,confidence);const auto r=s.run();
   if(!tick)generation=r.selector_target_generation;
   check(r.has_selected_detection&&r.fire_authority,"fresh complete person must remain directly authoritative");
   check(std::abs(r.target_x-x)<.001f&&std::abs(r.target_y-(y+100*ratio))<.001f,
       "drifting cue must not displace a continuously visible stationary person");
   check(r.selector_target_generation==generation,"cue conflict cannot replace person identity");
#ifndef PERSON_CUE_AUTHORITY_BASELINE
   check(r.motion_cue_id==0,"losing cue cannot override the winning person's motion source");
   check(r.selection_diagnostics.person_localization_weight>r.selection_diagnostics.cue_localization_weight,
       "diagnostics must expose person priority");
#endif
  }
 }
}
void full_body_scale_remains_person_owned() {
 for(unsigned seed:{441109u,7919u,20261109u,104729u})for(int frames:{40,600}) {
  Scene s;std::mt19937 rng(seed);const float phase=(rng()%1000)*.01f;
  for(int tick=0;tick<frames;++tick) {
   const float scale=1+.3f*std::sin(tick*.07f+phase);
   const int x=310+int(8*std::sin(tick*.03f)),y=180+int(7*std::cos(tick*.04f));
   s.next(x,y);s.body(x,y+15*scale,50*scale,100*scale);const auto r=s.run();
   check(r.has_selected_detection&&std::abs(r.target_y-(y+50*scale))<.001f,
       "fresh coherent full-body scale must not yield to a historical cue offset");
  }
 }
}
void person_priority_preserves_occlusion_reference() {
 Scene s;s.next(320,185);s.body(320,200);const auto first=s.run();
 s.next(320,209);s.body(320,200);const auto visible=s.run();
 check(visible.has_selected_detection&&std::abs(visible.target_y-first.target_y)<.001f,
     "current person wins over an unsupported current cue pairing");
 s.next(320,209);const auto hidden=s.run();
 check(hidden.has_target&&!hidden.has_selected_detection&&
     std::abs(hidden.target_y-(209+first.target_y-185))<.001f,
     "losing current cue authority must not erase the previously calibrated occlusion reference");
}
void current_person_outvotes_competing_cue_pairings() {
 Scene s;s.next(320,165);s.body(320,200);const auto first=s.run();
 for(int tick=0;tick<40;++tick) {
  s.next(320,165);s.marker(320,185);s.body(320,200);const auto r=s.run();
  check(r.has_selected_detection&&std::abs(r.target_y-first.target_y)<.001f,
      "cue association changes cannot revoke coherent current person authority");
 }
}
void explicit_upper_body_truncation_retains_reference() {
 for(unsigned seed:{11093u,34549u,78101u,104723u})for(int frames:{40,600}) {
  Scene s;std::mt19937 rng(seed);const int x=290+int(rng()%50),y=180+int(rng()%20);
  s.next(x,y);s.body(x,y+15);const auto ref=s.run();
  for(int tick=0;tick<frames;++tick) {
   const int cx=x+int(5*std::sin(tick*.03f)),cy=y+int(8*std::cos(tick*.03f));
   s.next(cx,cy);if(tick<frames/2)s.body(cx,cy+15,50,60,.99f);
   const auto r=s.run();check(r.has_target&&!r.has_selected_detection&&!r.fire_authority,
       "class confidence alone cannot promote a clearly truncated body");
   check(std::abs(r.target_y-(cy+ref.target_y-y))<.001f,"clear truncation preserves the anatomical cue offset");
   check(r.motion_cue_id!=0,"cue still supplies motion during occlusion");
  }
  s.next(x,y);s.body(x,y+15);check(s.run().has_selected_detection,"complete body resumes immediately");
 }
}
#ifndef PERSON_CUE_AUTHORITY_BASELINE
void evidence_weights_respect_freshness_and_geometry() {
 for(float confidence:{.4f,.5f,.75f,.99f}) {
  auto w=weigh_person_cue({true,true,true,confidence,true,true,1});
  check(w.owner==LocalizationOwner::Person&&w.person>w.cue,"admitted coherent person outweighs cue");
  w=weigh_person_cue({true,true,false,confidence,true,true,1});
  check(w.owner==LocalizationOwner::Cue&&w.person==0,"truncated geometry cannot use class confidence as anatomy");
 }
 check(weigh_person_cue({false,true,true,1,true,true,1}).owner==LocalizationOwner::Cue,"stale person has no authority");
 check(weigh_person_cue({false,true,true,1,false,true,1}).owner==LocalizationOwner::None,"both stale supplies no output");
 check(weigh_person_cue({true,false,true,.3f,true,true,1}).owner==LocalizationOwner::Cue,"weak body cannot override current cue reference");
}
#endif
#ifndef PERSON_CUE_AUTHORITY_STANDALONE
void drifting_cue_cannot_steer_complete_person_chain() {
 for(unsigned seed:{110909u,22003u,44549u,130003u})for(int frames:{40,600}) {
  Scene s;std::mt19937 rng(seed);double now=1;
  const int cue_step=1+int(rng()%3);
  controller_native::NativeGamepadController controller(controller_native::incident_fixture::base_config(50,190),&now);
  for(int tick=0;tick<frames;++tick) {
   const int cy=206+std::min(65,tick*cue_step);
   s.next(320,cy);s.body(320,221);
   // Supply a visible, stationary person texture. A black empty box with the
   // cue as its only texture would test tracking a UI mark as appearance.
   for(int y=221;y<321;++y)for(int x=295;x<345;++x) {
    const auto value=static_cast<unsigned char>(40+(x*73+y*151+x*y*13)%180);
    auto* p=&s.pixels[(y*640+x)*4];p[0]=p[1]=p[2]=value;
   }
   s.marker(320,cy);auto r=s.run();
   now=r.captured_at_ns*1e-9;controller.submit_vision_snapshot(runtime_app::adapt_vision_result(r));
   const auto output=controller.build_output(controller_native::incident_fixture::ads_input());
   const auto& plan=controller.last_target_plan();
   check(plan.direct_person_observation&&!plan.cue_continuation&&std::abs(plan.source_aim_px.y-256)<.001f,
       "controller must consume the winning complete person point");
   if(std::abs(output.right_y)>=.001f)throw std::runtime_error(
       "cue drift cannot manufacture vertical control: tick="+std::to_string(tick)+
       " output_y="+std::to_string(output.right_y)+" motion_cue="+std::to_string(r.motion_cue_id)+
       " aim_y="+std::to_string(r.target_y));
  }
 }
}
#endif
}
void register_person_cue_authority_tests(native_test::Registry& registry) {
 registry.add_case("BaseVisionSelection","fresh_person_outvotes_drifting_cue",continuous_person_outvotes_drifting_cue);
 registry.add_case("BaseVisionSelection","fresh_person_owns_uniform_scale",full_body_scale_remains_person_owned);
 registry.add_case("BaseVisionSelection","person_priority_preserves_occlusion_reference",person_priority_preserves_occlusion_reference);
 registry.add_case("BaseVisionSelection","fresh_person_outvotes_competing_cues",current_person_outvotes_competing_cue_pairings);
 registry.add_case("BaseVisionSelection","explicit_truncation_retains_cue_reference",explicit_upper_body_truncation_retains_reference);
#ifndef PERSON_CUE_AUTHORITY_BASELINE
 registry.add_case("BaseVisionSelection","person_cue_evidence_weights",evidence_weights_respect_freshness_and_geometry);
#endif
#ifndef PERSON_CUE_AUTHORITY_STANDALONE
 registry.add_case("BaseEndToEnd","drifting_cue_cannot_steer_fresh_person",drifting_cue_cannot_steer_complete_person_chain);
#endif
}
#ifdef PERSON_CUE_AUTHORITY_STANDALONE
int main(int argc,char**argv) {native_test::Registry r;register_person_cue_authority_tests(r);return native_test::run(r,argc,argv,"PersonCueAuthority");}
#endif
