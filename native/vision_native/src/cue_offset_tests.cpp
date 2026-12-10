#include "vision_native/target_selector.h"
#include "vision_native/cue_acquisition_policy.h"
#include "test_support/native_test_registry.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <random>
#include <stdexcept>
#ifndef CUE_OFFSET_STANDALONE
#include "controller_native/incident_fixture_support.h"
#include "runtime_app/selection_execution_feedback.h"
#include "runtime_app/vision_controller_adapter.h"
#endif
namespace {
using namespace vision_native;
void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}
struct Scene {
 VisionTargetSelector selector;
 DetectionBatch batch;std::vector<unsigned char> pixels=std::vector<unsigned char>(640*512*4);
 explicit Scene(float ratio=.25f):selector{640,512,190,true,ratio,.65f}{selector.set_cue_identity_enabled(true);batch.captured_at_ns=1000000000;}
 void next(int x,int y){batch.captured_at_ns+=10000000;++batch.frame_id;batch.detections.clear();std::fill(pixels.begin(),pixels.end(),0);
  marker(x,y);}
 void marker(int x,int y){for(int j=-5;j<=5;++j)for(int i=-5;i<=5;++i)if(i*i+j*j>=9&&i*i+j*j<=25){auto*p=&pixels[((y+j)*640+x+i)*4];p[0]=p[2]=255;}}
 void body(int x,int y,float scale,bool upper_body=false){Detection d;const float horizontal=upper_body?1.f:scale;
  d.x1=x-15*horizontal;d.x2=x+35*horizontal;d.y1=y+15*horizontal;d.y2=d.y1+100*scale;d.conf=.95f;batch.detections.push_back(d);}
 VisionResult run(const pipeline_contract::UserAimIntent* intent=nullptr){
  const VisionTargetSelector::ColorFrameView frame{pixels.data(),640,512,2560,0,0,640,512,PixelFormat::BGRA8};
  auto r=intent ? selector.select_with_frame(batch,frame,*intent) : selector.select_with_frame(batch,frame);
  r.frame_id=batch.frame_id;r.frame_updated=true;r.captured_at_ns=r.result_at_ns=batch.captured_at_ns;return r;}
};
void contracting_person_cannot_relearn_cue_offset(){
 for(float ratio:{.25f,.35f})for(bool upper_body:{false,true})
 for(unsigned seed:{61106u,731u,52837u,101141u})for(int duration:{40,600}){
  Scene s(ratio);std::mt19937 rng(seed);const int x=280+int(rng()%50),y=175+int(rng()%30);
  s.next(x,y);s.body(x,y,1);const auto initial=s.run();require(initial.has_selected_detection,"complete seed");
  const float dx=initial.target_x-x,dy=initial.target_y-y;
  float expected_dx=dx,expected_dy=dy;
  for(int tick=0;tick<duration;++tick){const int cx=x+int(8*std::sin(tick*.04)),cy=y+int(6*std::sin(tick*.05));
   const float scale=upper_body ? std::max(.2f,.6f-tick*.02f) : std::max(.2f,1-(tick+1)*.04f);
   s.next(cx,cy);if(tick<25)s.body(cx,cy,scale,upper_body);
   auto r=s.run();require(r.has_target,"current unique cue must preserve target through occlusion");
   require(r.target_y>cy+5.5f,"aim point must remain outside the marker");
   if(!upper_body && tick<25 && scale>=.5f)require(r.has_selected_detection,"coherent full-body scale remains person owned");
   if(r.has_selected_detection){require(!upper_body,"clear upper-body truncation cannot redefine anatomy");expected_dx=dx*scale;expected_dy=dy*scale;}
   require(std::abs(r.target_x-cx-expected_dx)<.001f&&std::abs(r.target_y-cy-expected_dy)<.001f,
       "clear truncation preserves the reliable offset; coherent scale updates it");
   if(!r.has_selected_detection)require(!r.fire_authority,"cue-derived geometry is aim only");
  }
  s.next(x,y);s.body(x,y,1);require(s.run().has_selected_detection,"complete body returns immediately");
  // A complete body moving relative to its UI marker must refresh in either
  // direction; preserving an occlusion offset must not freeze real anatomy.
  s.next(x,y);s.body(x,y,1);s.batch.detections[0].y1-=5;s.batch.detections[0].y2-=5;
  require(s.run().has_selected_detection,"complete translated body remains primary");
  s.next(x,y);const auto updated=s.run();
  require(updated.has_target&&std::abs(updated.target_y-y-(dy-5))<.001f,
      "complete body refreshes a smaller valid cue offset");
  // Uniform complete-body scaling after ADS stays person-owned (Nov 9).
  s.next(x,y);s.body(x,y,1.1f);require(s.run().has_selected_detection,"larger complete body refreshes");
  for(int i=0;i<12;++i){s.next(x,y);if(i<8)s.body(x,y,1.05f);const auto held=s.run();
   require(held.has_target&&std::abs(held.target_y-y-dy*1.05f)<.001f,
       "post-ADS coherent body owns the latest measured offset");}
 }
}
void enemy_cue_switch_preserves_person_and_friend(){
 for(bool modern:{false,true}) {
  Scene s;s.selector.set_cue_identity_enabled(modern);s.selector.set_enemy_cue_enabled(false);
  s.next(320,185);s.body(320,185,1);const auto person=s.run();
  require(person.has_target&&person.has_selected_detection&&!person.enemy_cue_current,
      "cue off preserves direct person acquisition without marker ownership");
  s.next(320,185);const auto gap=s.run();
  require(!gap.has_target,"cue off cannot continue a hidden person from a marker");
  s.selector.reset();s.next(320,185);s.body(320,185,1);
  for(size_t p=0;p<s.pixels.size();p+=4){s.pixels[p+1]=s.pixels[p+2];s.pixels[p+2]=0;}
  const auto friendly=s.run();
  require(!friendly.has_target&&friendly.detections[0].is_friendly,
      "cue off must retain image-based friendly veto");
  s.selector.reset();s.next(320,185);s.body(320,185,1);
  auto& d=s.batch.detections[0];d.has_cue_point=true;d.cue_x=320;d.cue_y=185;d.cue_score=1;d.color_bonus=10000;
  s.batch.has_external_cue=true;s.batch.external_cue_x=320;s.batch.external_cue_y=185;s.batch.external_cue_score=1;
  const auto annotated=s.selector.select(s.batch);
  require(annotated.has_target&&!annotated.enemy_cue_current&&!annotated.detections[0].has_cue_point,
      "external cue annotations cannot bypass the Profile switch");
 }
 Scene s;s.next(320,200);s.run();s.next(320,200);require(s.run().has_target,"cue remains enabled by default");
 s.selector.set_enemy_cue_enabled(false);s.next(320,200);
 require(!s.run().has_target,"disabling cue clears prior cue-only ownership");
 s.selector.set_enemy_cue_enabled(true);s.next(320,200);s.run();s.next(320,200);
 require(s.run().has_target,"re-enabling cue restores acquisition");
}
void clipped_body_cannot_aim_at_cue(){
 Scene s;
 for(int i=0;i<8;++i){s.next(320,200);if(i<4){Detection d;d.x1=240;d.x2=400;d.y1=96;d.y2=512;d.conf=.95f;s.batch.detections.push_back(d);}
  const auto r=s.run();if(r.has_target){require(r.target_y>205.5f,"clipped body must not establish a zero cue offset");require(!r.has_body_box&&!r.fire_authority,"invalid body anatomy cannot grant body/fire authority");}
  if(i>=1)require(r.has_target,"unique cue retains configured fallback acquisition");
 }
}

// Boxes and marker centres from the November 19 recording, in the 640x512 capture.
// Synthetic pixels isolate the HUD shape from clothing, hit effects and the sight.
void november19_observed_fragment_geometry() {
 for (bool cue_enabled : {true, false}) {
  for (int episode : {26, 35}) {
   Scene s(.30f);
   s.selector.set_enemy_cue_enabled(cue_enabled);
   const int x=episode==26 ? 312 : 319, y=episode==26 ? 249 : 245;
   auto frame=[&](float left,float top,float right,float bottom,int marker_y) {
    s.next(x,marker_y);
    for (int j=-8;j<=8;++j) for (int i=-8+std::abs(j);i<=8-std::abs(j);++i) {
     auto* pixel=&s.pixels[((marker_y+j)*640+x+i)*4];pixel[0]=pixel[2]=255;
    }
    Detection d;d.x1=left;d.y1=top;d.x2=right;d.y2=bottom;d.conf=.85f;
    s.batch.detections.push_back(d);return s.run();
   };
   auto fragment=[&] {return episode==26 ? frame(301.333f,235.5f,327.667f,280.5f,y)
                                        : frame(302,226.333f,334.833f,291.167f,y);};
   const auto first=fragment();
   require(first.has_selected_detection && first.aim_authority && first.target_y>y+9,
       "a credible fragment in the first capture must acquire on the visible person immediately");
   s.selector.reset();
   for (int i=0;i<3;++i) frame(x-15,y-14,x+16,y+44,y-54);
   const auto hit=fragment();
   require(hit.has_target && hit.aim_authority && hit.target_y>y+9,
       "26.20/35.90: a body fragment must still attract below its embedded diamond");
   require(hit.target_y<=s.batch.detections[0].y2 && hit.has_aim_region &&
       hit.aim_region_y1<=hit.target_y && hit.target_y<=hit.aim_region_y2,
       "fragment point and region must be supported by the same visible body");
   const auto full=frame(x-22,y+10,x+22,y+110,y);
   require(full.has_selected_detection && std::abs(full.target_y-(y+40))<.01f,
       "a complete returning person must use the configured point immediately");
   s.next(x,y+3);const auto gap=s.run();
   if(cue_enabled) require(gap.has_target && !gap.fire_authority &&
       std::abs(gap.target_y-(full.target_y+3))<.01f,"cue must translate the recovered anatomy");
   else require(!gap.has_target,"excluding HUD pixels must not enable cue-only acquisition");
  }
 }
}

void first_pickup_uses_current_person_extent() {
 // Replay the geometry preceding 35.258 s. The first full box is an unowned
 // proposal; use ordinary pickup confirmation to reproduce that condition.
 for (int offset : {-21,0,17}) for (bool same_person : {true,false}) {
  Scene s(.30f);
  auto observe=[&](float l,float t,float r,float b,float conf) {
   s.batch.captured_at_ns+=8333333;++s.batch.frame_id;
   Detection d;d.x1=l+offset;d.x2=r+offset;d.y1=t;d.y2=b;d.conf=conf;
   s.batch.detections={d};return s.run();
  };
  const float shift=same_person ? 0.f : 60.f;
  require(!observe(287.17f+shift,189.83f,323.f+shift,263.5f,.45f).has_target,"unconfirmed proposal");
  const auto first=observe(292.83f,191.17f,319.33f,222.17f,.538f);
  require(first.has_selected_detection && first.aim_authority,"upper slice must acquire immediately");
  require(std::abs(first.target_y-200.47f)<.05f,"box overlap alone cannot establish a previous person's anatomy");
  const auto recovering=observe(288.83f,190.5f,322.33f,239.33f,.806f);
  require(std::abs(recovering.target_y-205.15f)<.05f,"recovering box must use the currently visible person");
  const auto full=observe(286.83f,189.67f,321.83f,266.83f,.857f);
  require(std::abs(full.target_y-212.818f)<.01f,"complete geometry takes effect on its first frame");
 }
}
void nearby_people_alternate_at_pickup() {
 using namespace pipeline_contract;
 for (unsigned seed : {119u, 4349u, 7411u}) {
  std::mt19937 rng(seed);
  for (int sample=0;sample<24;++sample) for (bool handover : {false,true}) {
   Scene s(.30f);
   const int direction=sample%2 ? -1 : 1;
   const float bx=320.f+direction*(5+int(rng()%7)), ax=bx-direction*(4+int(rng()%8));
   const float top=241.f+int(rng()%5);
   UserAimIntent input{};
   input.valid=input.aiming=input.independent_axes=input.has_direction=handover;
   input.strength=handover ? 1.f : 0.f;
   input.direction.x=float(direction);
   if (handover) input.purpose=UserAimIntentPurpose::HandoverTarget;
   auto frame=[&](float x,float y,float w,float h,float confidence,const UserAimIntent& intent) {
    s.batch.captured_at_ns+=8333333;++s.batch.frame_id;
    Detection d;d.x1=x-w/2;d.x2=x+w/2;d.y1=y;d.y2=y+h;d.conf=confidence;
    s.batch.detections={d};
    return s.selector.select_with_frame(s.batch,{s.pixels.data(),640,512,2560,0,0,640,512,PixelFormat::BGRA8},intent);
   };
   require(!frame(ax,top-1,36,74,.45f,{}).has_target,"A is an unconfirmed proposal");
   auto check=[&](const VisionResult& r,float x,float y) {
    require(r.has_selected_detection && r.aim_authority && std::abs(r.target_x-x)<.01f &&
        std::abs(r.target_y-y)<.01f,"alternating nearby detections must publish the current person's chest");
   };
   const auto first=frame(bx,top,28,32,.85f,input);
   check(first,bx,top+9.6f);
   if (handover) require(first.intent_applied,"explicit handover must reach selection");
   // Release the input immediately: the next frame cannot rely on an intent veto.
   check(frame(bx+direction*4,top,34,49,.85f,{}),bx+direction*4,top+14.7f);
   check(frame(ax,top-1,36,74,.85f,{}),ax,top-1+22.2f);
   check(frame(bx,top,28,32,.85f,input),bx,top+9.6f);
  }
 }
}
void cue_recovery_keeps_anatomy_and_search_coordinates_separate(){
 Scene s;s.next(320,185);s.body(320,185,1);const auto initial=s.run();
 float offset_x=initial.target_x-320,offset_y=initial.target_y-185;
 for(int i=1;i<=20;++i){s.next(320+i/4,185);s.body(320+i/4,185,std::max(.3f,1-i*.04f));const auto r=s.run();
  if(r.has_selected_detection){offset_x=r.target_x-(320+i/4);offset_y=r.target_y-185;}}
 for(int i=0;i<6;++i){s.batch.captured_at_ns+=10000000;s.batch.detections.clear();std::fill(s.pixels.begin(),s.pixels.end(),0);
  require(!s.run().has_target,"a retained offset cannot actuate an empty frame");}
 s.next(328,186);const auto recovered=s.run();
 require(recovered.has_target&&!recovered.fire_authority,"recent cue must recover after a short complete gap");
 require(std::abs(recovered.target_x-328-offset_x)<.001f&&
     std::abs(recovered.target_y-186-offset_y)<.001f,
     "cue search translation must not subtract an anatomical hold from a fragment point");
}
void marker_geometry_rejects_zero_cold_offset(){
 const std::vector<CueObservation> cues{{320,200,11,1,1}};
 for(float offset:{0.f,1.f,5.5f})require(!choose_cue_acquisition(cues,{}, {320,256,640,512,190,offset}),
     "cold cue point must be below the marker footprint");
 require(choose_cue_acquisition(cues,{}, {320,256,640,512,190,10}).has_value(),"minimum supported offset is outside marker");
 Scene s;for(float offset:{0.f,9.f}){bool threw=false;try{s.selector.set_cue_pickup_offset_y(offset);}catch(const std::invalid_argument&){threw=true;}
  require(threw,"configuration cannot aim directly into cue");}
}
void cold_partial_reference_yields_to_returning_body(){
 // The model initially sees only the upper body. The head/cue correspondence
 // stays fixed while the lower extent becomes visible; this is not uniform
 // scale. Both direct acquisition and cue -> partial -> full must recover.
 for(unsigned seed:{121126u,731u,52837u,101141u})for(int duration:{40,600})
 for(float ratio:{.25f,.35f})for(bool cue_first:{false,true}){
  Scene s(ratio);std::mt19937 rng(seed);const int x=290+int(rng()%40),y=175+int(rng()%25);
  if(cue_first){
   for(int i=0;i<3;++i){s.next(x,y);const auto r=s.run();
    if(i)require(r.has_target&&r.aim_authority&&!r.fire_authority,"cold cue must still acquire without a body");}
  }
  s.next(x,y);s.body(x,y,.5f,true);const auto partial=s.run();
  require(partial.has_target&&partial.aim_authority,"first partial body must retain acquisition");
  const auto generation=partial.selector_target_generation;
  for(int tick=0;tick<duration;++tick){
   const int cx=x+int(5*std::sin(tick*.07)),cy=y+int(4*std::cos(tick*.05));
   s.next(cx,cy);const auto held=s.run();
   require(held.has_target&&held.aim_authority&&!held.fire_authority,"cue alone must keep aim-only attraction");
  }
  s.next(x,y);s.body(x,y,1);const auto full=s.run();
  require(full.has_selected_detection,"returning lower body must replace a first-frame partial reference immediately");
  require(full.selector_target_generation==generation,"body correction cannot manufacture a target switch");
  require(std::abs(full.target_y-(y+15+100*ratio))<.001f,"returning body must correct the provisional chest point");
  for(int tick=0;tick<20;++tick){
   s.next(x,y);if(tick%3==0)s.body(x,y,.5f,true);const auto r=s.run();
   require(r.has_target&&std::abs(r.target_y-full.target_y)<.001f,
       "cue and recurring partial detections must preserve the corrected reference");
  }
 }
}
void unpaired_scaled_person_does_not_discard_recovered_cue(){
 // Rounded geometry from clip 13:23:14, frames 93404 / 93564. A current
 // proportional body can own localization without proving its old cue false.
 Scene s(.35f);
 const auto body=[&](float l,float t,float r,float b){
  Detection d;d.x1=l;d.y1=t;d.x2=r;d.y2=b;d.conf=.9f;s.batch.detections.push_back(d);
 };
 s.next(282,170);body(264.833f,181,305,235.833f);require(s.run().has_target,"partial seed");
 s.next(282,170);body(264.333f,182.333f,311.5f,269.833f);require(s.run().has_target,"recovered body");
 s.next(282,170);body(269.333f,173.833f,304.667f,240.167f);require(s.run().has_target,"coherent body scale");
 for(int i=0;i<45;++i){s.next(282+i*2,170+i*3/5);require(s.run().has_target,"moving cue");}
 s.next(372,197);body(335,214.667f,366.333f,275.333f);s.run();
 s.next(374,197);const auto r=s.run();
 require(r.has_target&&r.aim_authority&&!r.fire_authority,
     "an unpaired coherent body must not discard cue continuity without independent contradiction");
}
void cue_scale_and_elevation_compensation() {
 Scene s(.30f);
 const int x = 320, y = 180;
 auto draw_disc = [&](int cx, int cy, int r) {
  for (int j = -r; j <= r; ++j)
   for (int i = -r; i <= r; ++i)
    if (i * i + j * j <= r * r) {
     auto* p = &s.pixels[((cy + j) * 640 + cx + i) * 4];
     p[0] = p[2] = 255;
    }
 };
 // Seed at reference distance with 9x9 disc (r=4) and full upright body (50x100)
 s.batch.captured_at_ns += 10000000; ++s.batch.frame_id; s.batch.detections.clear();
 std::fill(s.pixels.begin(), s.pixels.end(), 0);
 draw_disc(x, y, 4);
 s.body(x, y, 1.f);
 const auto seeded = s.run();
 require(seeded.has_selected_detection, "seed full person with cue");
 const float ref_dy = seeded.target_y - y;

 // 1. World-space cue grows during cue_hold (closer target: r=4 -> r=7, i.e. 9px -> 15px)
 // Offset must scale proportionally downward while staying below marker.
 float closer_dy = ref_dy;
 for (int i = 0; i < 8; ++i) {
  s.batch.captured_at_ns += 10000000; ++s.batch.frame_id; s.batch.detections.clear();
  std::fill(s.pixels.begin(), s.pixels.end(), 0);
  draw_disc(x, y, 7);
  const auto held = s.run();
  require(held.has_target && !held.fire_authority, "cue_hold maintains aim-only target while scaling closer");
  require(held.target_y > y + 7.5f, "scaled cue_hold stays below marker");
  closer_dy = held.target_y - y;
 }
 require(closer_dy > ref_dy * 1.25f, "closer world-space cue scales aim offset downward proportionally");

 // 2. World-space cue shrinks during cue_hold (farther target: r=7 -> r=3, i.e. 7px)
 // Offset must contract proportionally upward relative to closer_dy.
 float farther_dy = closer_dy;
 for (int i = 0; i < 12; ++i) {
  s.batch.captured_at_ns += 10000000; ++s.batch.frame_id; s.batch.detections.clear();
  std::fill(s.pixels.begin(), s.pixels.end(), 0);
  draw_disc(x, y, 3);
  const auto held = s.run();
  require(held.has_target && !held.fire_authority, "cue_hold maintains aim-only target while scaling farther");
  require(held.target_y > y + 3.5f, "contracted cue_hold stays below marker");
  farther_dy = held.target_y - y;
 }
 require(farther_dy < ref_dy * 0.90f, "farther world-space cue contracts aim offset proportionally");
}
void cue_side_turn_and_template_lateral_snap() {
 Scene s(.30f);
 const int x = 320, y = 180;
 auto draw_disc = [&](int cx, int cy, int r) {
  for (int j = -r; j <= r; ++j)
   for (int i = -r; i <= r; ++i)
    if (i * i + j * j <= r * r) {
     auto* p = &s.pixels[((cy + j) * 640 + cx + i) * 4];
     p[0] = p[2] = 255;
    }
 };
 auto draw_textured_torso = [&](int cx, int cy) {
  for (int j = -20; j <= 20; ++j)
   for (int i = -16; i <= 16; ++i) {
    const int px = cx + i, py = cy + j;
    if (px < 0 || px >= 640 || py < 0 || py >= 512) continue;
    // Non-periodic coat + bright shirt + dark tie silhouette for unique ZNCC peak.
    unsigned char v = 55;
    if (std::abs(i) <= 1) v = 30;
    else if (std::abs(i) <= 5) v = 225;
    else if (std::abs(i) <= 11) v = static_cast<unsigned char>(120 - std::abs(i) * 4);
    auto* p = &s.pixels[(py * 640 + px) * 4];
    p[0] = p[1] = p[2] = v;
   }
 };
 // Seed frontal body (50x100) centered at x=320 under cue at (320,180)
 s.batch.captured_at_ns += 10000000; ++s.batch.frame_id; s.batch.detections.clear();
 std::fill(s.pixels.begin(), s.pixels.end(), 0);
 draw_disc(x, y, 4);
 draw_textured_torso(x, y + 45);
 Detection frontal;
 frontal.x1 = x - 25.f; frontal.x2 = x + 25.f;
 frontal.y1 = y + 15.f; frontal.y2 = frontal.y1 + 100.f; frontal.conf = .95f;
 s.batch.detections.push_back(frontal);
 const auto r0 = s.run();
 require(r0.has_selected_detection && std::abs(r0.target_x - x) < .5f, "frontal seed centered");

 // 1. Side turn: height stays 100, width narrows 50 -> 32, torso shifts +10 px right of cue.
 s.batch.captured_at_ns += 10000000; ++s.batch.frame_id; s.batch.detections.clear();
 std::fill(s.pixels.begin(), s.pixels.end(), 0);
 draw_disc(x, y, 4);
 draw_textured_torso(x + 10, y + 45);
 Detection side;
 side.x1 = (x + 10) - 16.f; side.x2 = (x + 10) + 16.f;
 side.y1 = y + 15.f; side.y2 = side.y1 + 100.f; side.conf = .95f;
 s.batch.detections.push_back(side);
 const auto r1 = s.run();
 require(r1.has_selected_detection, "height-preserving side turn stays person-owned");
 require(std::abs(r1.target_x - (x + 10.f)) < .5f, "side turn updates lateral aim offset immediately");

 // 2. Enter cue_hold (no YOLO box) while torso shifts another +10 px right (to x+20) relative to cue.
 // Local template lateral snap must pull target_x from nominal (x+10) onto real torso (x+20).
 s.batch.captured_at_ns += 10000000; ++s.batch.frame_id; s.batch.detections.clear();
 std::fill(s.pixels.begin(), s.pixels.end(), 0);
 draw_disc(x, y, 4);
 draw_textured_torso(x + 20, y + 45);
 const auto r2 = s.run();
 require(r2.has_target && !r2.fire_authority, "cue_hold stays active and aim-only");
 require(std::abs(r2.target_x - (x + 20.f)) <= 2.f,
     "cue_hold lateral template snap pulls aim onto shifted side torso");
}
#ifndef CUE_OFFSET_STANDALONE
void cue_gap_manual_output(bool reverse) {
 using namespace controller_native;
 using namespace pipeline_contract;
 for (unsigned seed : {119u,4349u,7411u}) {
  std::mt19937 rng(seed);
  for (bool normalized : {false,true}) for (int sign : {-1,1}) for (int missed : {1,2}) {
   Scene scene(.30f);
   double now=10;
   auto config=incident_fixture::base_config(50,190);
   config.ai_aim.normalized_assist_parameters=normalized;
   NativeGamepadController controller(config,&now);
   UserAimIntent previous_intent{};
   std::uint64_t a_generation=0,b_generation=0;
   const int cue_y=216+int(rng()%4);
   const int a=320-sign*(55+int(rng()%4));
   const int c=320+sign*(reverse ? -75 : 85);
   bool other_axis_followed=false;
   bool selected_c=false;
   // Prescribed screen positions at 125 Hz; sample the composed pad at 1 kHz,
   // including the ticks between captures. Publish the preceding tick's intent.
   for (int tick=0;tick<=224;++tick) {
    now=10+tick*.001;
    const bool missing=tick>=184 && tick<184+missed*8;
    const int capture_tick=tick-tick%8;
    const int b=320+sign*(36-(reverse ? 0 : std::clamp((capture_tick-104)/2,0,54)));
    float pull=tick<80 ? 0.f : tick<120 ? .65f : .22f;
    if (reverse && tick>=184) pull=-pull;
    const auto prep=controller.begin_tick(incident_fixture::ads_input(sign*pull));
    if (tick%8==0) {
     scene.next(tick<80 ? a : b,cue_y);
     scene.batch.captured_at_ns=10000000000ull+tick*1000000ull;
     const auto person=[&](int x) {
      Detection d;
      d.x1=x-18; d.x2=x+18; d.y1=cue_y+15; d.y2=d.y1+100; d.conf=.95f;
      scene.batch.detections.push_back(d);
     };
     if (tick<88) {
      if (tick>=80) scene.marker(a,cue_y);
      person(a);
     }
     if (tick>=80 && !missing) person(b);
     // In the reversal case only B's cue is available throughout the gap.
     if (tick>=184 && !(reverse && missing)) {
      scene.marker(c,cue_y);
      person(c);
     }
     const auto result=scene.run(&previous_intent);
     if (tick>=184 && result.has_selected_detection && result.target_x==c) selected_c=true;
     controller.submit_vision_snapshot(runtime_app::adapt_vision_result(result));
    }
    const auto output=controller.build_output_from_sampled_input();
    const auto& plan=controller.last_target_plan();
    if (tick==72) a_generation=plan.selector_target_generation;
    if (tick==176) {
     b_generation=plan.selector_target_generation;
     require(a_generation && b_generation!=a_generation && plan.source_aim_px.x==b,
         "fixture must transfer from A to B before losing its box");
    }
    if (selected_c) {
     require(plan.selector_target_generation==b_generation+1 && plan.source_aim_px.x==c,
         "visible C must reach control immediately and returning B must not steal it");
    } else if (missing) {
     require(plan.cue_continuation && plan.selector_target_generation==b_generation &&
         plan.source_aim_px.x==b,"B's current cue must retain B and move its chest with it");
     require(std::abs(output.right_x-sign*pull)<1.e-5f,
         reverse ? "B cue opposed 22% reversal on final pad" : "B cue braked 22% transfer on final pad");
     other_axis_followed |= output.right_y<-.001f;
    }
    if (tick==224) {
     require(other_axis_followed,"unheld vertical axis must continue assisting during the gap");
     require(selected_c,"continued transfer or reversal must acquire visible C");
    }
    const auto stick=prep.intent.filtered_right;
    previous_intent.intent_id=tick+1;
    previous_intent.timestamp={now};
    previous_intent.aiming=true;
    previous_intent.independent_axes=prep.intent.independent_right_axes;
    previous_intent.purpose=prep.intent.right_purpose;
    previous_intent.strength=std::hypot(stick.x,stick.y);
    previous_intent.has_direction=previous_intent.valid=previous_intent.strength>0;
    if (previous_intent.valid) previous_intent.direction={
        stick.x/previous_intent.strength,-stick.y/previous_intent.strength};
    previous_intent.execution=runtime_app::selection_execution_feedback(
        plan,controller.last_output_components(),true,now,controller.visual_output_deadline_seconds(50));
   }
  }
 }
}
void cue_gap_release_output(bool oscillate) {
 using namespace controller_native;
 for (unsigned seed : {73u,2027u,61106u}) {
  std::mt19937 rng(seed);
  for (int sign : {-1,1}) for (bool vertical : {false,true}) for (int gap_frames : {1,2,80})
  for (bool diagonal : {false,true}) {
   Scene scene(.30f);
   const int axis_error=32+int(rng()%9);
   // Scene::body places the chest 10 px right and 45 px below the marker.
   const int marker_x=310+(vertical ? (diagonal ? sign*36 : 9) : sign*axis_error);
   const int marker_y=211+(vertical ? -sign*axis_error : (diagonal ? -sign*30 : 9));
   double now=1;
   auto cfg=incident_fixture::base_config(50,190);
   cfg.ai_aim.normalized_assist_parameters=true;
   NativeGamepadController controller(cfg,&now);
   const int first_gap=gap_frames==80 ? (diagonal ? 176 : 80) : 336;
   const int end_gap=first_gap+gap_frames*8;
   const int period=12+int(rng()%5);
   float last_pad=0,last_ai=0;
   std::uint64_t generation=0;
   bool saw_cue_work=false;
   for (int tick=0;tick<end_gap+8;++tick) {
    now=1+tick*.001;
    const bool missing=tick>=first_gap && tick<end_gap;
    if (tick%8==0) {
     // Complete ADS on centered A before replaying the table's B Body Lock.
     const int x=diagonal && tick<64 ? 310 : marker_x;
     const int y=diagonal && tick<64 ? 211 : marker_y;
     scene.next(x,y);
     scene.batch.captured_at_ns=1000000000ull+tick*1000000ull;
     if (!missing) scene.body(x,y,1);
     controller.submit_vision_snapshot(runtime_app::adapt_vision_result(scene.run()));
    }
    // Cross 15% four ticks into a short gap; the long gap covers the whole
    // release from 22%. Oscillation stays between 14.9% and 15.1%.
    float pull=std::clamp(.22f-(tick-200)*.0005f,0.f,.22f);
    if (oscillate && tick>=340) pull=.15f-.001f*std::sin((tick-340)*6.2831853f/period);
    const float manual=tick<64 ? 0.f : -sign*pull;
    const float held=diagonal && tick>=64 ? -sign*.22f : 0.f;
    const auto pad=controller.build_output(incident_fixture::ads_input(
        vertical ? held : manual,vertical ? manual : held));
    const auto& plan=controller.last_target_plan();
    const auto shaped=controller.last_output_components().shaped_assist_stick;
    const float ai=vertical ? shaped.y : shaped.x;
    const float output=vertical ? pad.right_y : pad.right_x;
    if (tick==first_gap-1) generation=plan.selector_target_generation;
    if (missing) {
     if (!generation || plan.selector_target_generation!=generation || !plan.cue_continuation)
      throw std::runtime_error("release fixture lost cue owner: tick="+std::to_string(tick)+
          " gap="+std::to_string(gap_frames)+" vertical="+std::to_string(vertical)+
          " diagonal="+std::to_string(diagonal)+" sign="+std::to_string(sign));
     if (tick>first_gap || gap_frames<=2) {
      // Allow the underlying cue proposal to move; bound the extra change
      // on the final stick when the user's own motion is <=0.05% per tick.
      require(std::abs(output-last_pad)<=std::abs(ai-last_ai)+.025f,
          oscillate ? "cue toggled the final pad around 15%" : "cue snapped during slow release");
     }
     if (pull<=.15f && output*sign>.01f) saw_cue_work=true;
    }
    if (tick==end_gap) require(!plan.cue_continuation && plan.selector_target_generation==generation,
        "returning person must resume without rebuilding its identity");
    if (diagonal && tick>=end_gap) {
     require(plan.mode==pipeline_contract::ControlMode::BodyLockFollow,
         "returning B must exercise Body Lock");
     const float held_output=vertical ? pad.right_x : pad.right_y;
     if (held_output*(-sign)<.22f-1e-5f)
      throw std::runtime_error("returning body reduced the held axis: tick="+std::to_string(tick)+
          " gap="+std::to_string(gap_frames)+" mode="+std::to_string(int(plan.mode))+
          " output="+std::to_string(held_output));
     if (tick==end_gap+7) require(output*sign>0.f,
         "held orthogonal axis prevented the released axis from following the body");
    }
    last_pad=output;
    last_ai=ai;
   }
   require(saw_cue_work,"released axis must actually resume cue assistance");
  }
 }
}
void cue_offset_survives_complete_controller_chain(){
 for(float ratio:{.25f,.35f})
 for(unsigned seed:{9701u,10903u,21517u,30727u})for(int duration:{40,600}){
  Scene s(ratio);double now=1;std::mt19937 rng(seed);
  controller_native::NativeGamepadController controller(controller_native::incident_fixture::base_config(50,190),&now);
  const int x=280+int(rng()%70),y=180+int(rng()%30);std::uint64_t identity=0;
  for(int tick=0;tick<duration;++tick){s.next(x,y);if(tick<25)s.body(x,y,tick<5?1:std::max(.2f,.6f-(tick-5)*.02f),true);
   auto r=s.run();now=r.captured_at_ns*1e-9;controller.submit_vision_snapshot(runtime_app::adapt_vision_result(r));
   const auto output=controller.build_output(controller_native::incident_fixture::ads_input());const auto& plan=controller.last_target_plan();
   if(tick==0)identity=plan.target_id;
   require(identity&&plan.target_id==identity,"occlusion must retain controller target identity");
   require(std::abs(plan.source_aim_px.y-r.target_y)<.001f,"controller must preserve anatomical source point");
   if(tick>=5)require(std::abs(plan.source_aim_px.y-y-(15+100*ratio))<.001f&&plan.cue_continuation&&!plan.fire_authority,
       "controller must use cue-relative anatomy from the first contracting person frame");
   require(std::isfinite(output.right_x)&&std::isfinite(output.right_y),"bounded finite control");
  }
 }
}
#endif
}
void register_cue_offset_tests(native_test::Registry& registry){
 registry.add_case("BaseVisionSelection","november19_observed_fragment_geometry",november19_observed_fragment_geometry);
 registry.add_case("BaseVisionSelection","november19_initial_upper_slice",first_pickup_uses_current_person_extent);
 registry.add_case("BaseVisionSelection","nearby_people_alternate_at_pickup",nearby_people_alternate_at_pickup);
 registry.add_case("BaseVisionSelection","enemy_cue_switch_preserves_person_and_friend",enemy_cue_switch_preserves_person_and_friend);
 registry.add_case("BaseVisionSelection","cue_offset_survives_contracting_body",contracting_person_cannot_relearn_cue_offset);
 registry.add_case("BaseVisionSelection","cue_offset_clipped_body_never_marker",clipped_body_cannot_aim_at_cue);
 registry.add_case("BaseVisionSelection","cue_offset_zero_and_marker_footprint",marker_geometry_rejects_zero_cold_offset);
 registry.add_case("BaseVisionSelection","cue_offset_gap_recovery_coordinates",cue_recovery_keeps_anatomy_and_search_coordinates_separate);
 registry.add_case("BaseVisionSelection","cue_cold_partial_body_recovery",cold_partial_reference_yields_to_returning_body);
 registry.add_case("BaseVisionSelection","cue_recovered_unpaired_scale_continuity",unpaired_scaled_person_does_not_discard_recovered_cue);
 registry.add_case("BaseVisionSelection","cue_scale_and_elevation_compensation",cue_scale_and_elevation_compensation);
 registry.add_case("BaseVisionSelection","cue_side_turn_and_template_lateral_snap",cue_side_turn_and_template_lateral_snap);
#ifndef CUE_OFFSET_STANDALONE
 registry.add_case("BaseEndToEnd","cue_offset_person_ads_occlusion_chain",cue_offset_survives_complete_controller_chain);
 registry.add_case("BaseEndToEnd","cue_gap_continue_manual_output",[]{cue_gap_manual_output(false);});
 registry.add_case("BaseEndToEnd","cue_gap_reverse_manual_output",[]{cue_gap_manual_output(true);});
 registry.add_case("BaseEndToEnd","cue_gap_slow_release_output",[]{cue_gap_release_output(false);});
 registry.add_case("BaseEndToEnd","cue_gap_threshold_wave_output",[]{cue_gap_release_output(true);});
#endif
}
#ifdef CUE_OFFSET_STANDALONE
int main(int argc,char**argv){native_test::Registry registry;register_cue_offset_tests(registry);return native_test::run(registry,argc,argv,"CueOffsetTests");}
#endif
