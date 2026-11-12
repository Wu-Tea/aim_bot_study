#include "controller_native/incident_fixture_support.h"
#include "controller_native/output_composer.h"
#include "controller_native/runtime_config.h"
#include "runtime_app/vision_controller_adapter.h"
#include "record.h"
#include <deque>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <cmath>
using namespace controller_native;
int main(int argc,char**argv) {try {
 if(argc!=5)throw std::runtime_error("records config output.csv legacy(0|1)");
 const auto rows=study::read(argv[1]);auto cfg=load_runtime_config(argv[2]).gamepad;
 const bool legacy=std::stoi(argv[4])!=0;
 double now=10;NativeGamepadController c(cfg,&now);OutputComposer composer(cfg.output_transfer);
 std::ofstream out(argv[3]);out<<std::setprecision(9)<<"t,id,mode,observed,error_x,out_x,motion_x,motion_valid,source_x,desired_x\n";
 size_t i=0;std::deque<std::pair<double,ControllerVisionSnapshot>> pending;
 const double origin=rows.front().captured_at_ns*1e-9;
 for(int tick=0;tick<11860;++tick) {
  const double t=tick*.001;now=10+t;
  while(i<rows.size() && rows[i].captured_at_ns*1e-9-origin<=t+1e-8) {
   auto r=rows[i++];double rt=r.captured_at_ns*1e-9-origin;
   r.captured_at_ns=uint64_t(std::llround((10+rt)*1e9));r.result_at_ns=r.captured_at_ns+3'000'000;
   pending.emplace_back(rt+.003,runtime_app::adapt_vision_result(r));
  }
  while(!pending.empty() && pending.front().first<=t+1e-8) {c.submit_vision_snapshot(pending.front().second);pending.pop_front();}
  auto input=incident_fixture::ads_input(-.0117798f,.0274658f);input.left_trigger=((t>=2.37 && t<3.64)||(t>=7.56 && t<10.46))?1.f:0.f;
  // Recorded second-ADS submission boundary, shifted approximately to video PTS.
  // This is a fixed-picture open replay, never a reconstructed game loop.
  c.begin_tick(input,tick+1);auto frame=c.resolve_control_frame();
  if(composer.compose(frame)!=OutputComposeStatus::Ok)throw std::runtime_error("compose");
  auto value=*composer.finalized_output();c.observe_composed_output(value);
  if(tick==8559) {
   value.right_x=input.right_x;value.right_y=input.right_y;
   if(legacy)c.invalidate_delivery_history();
#ifndef PULSE_BASELINE
   else c.observe_delivered_output(value,true,now,true);
#endif
  } else c.observe_delivered_output(value,true,now);
  const auto&p=c.last_target_plan();const auto&d=c.last_output_components();
  out<<t<<','<<p.target_id<<','<<int(p.mode)<<','<<p.direct_person_observation<<','<<p.error_px.x<<','<<value.right_x<<','<<d.bodylock_motion_stick.x<<','<<p.bodylock_target_motion_valid<<','<<p.source_aim_px.x<<','<<p.aim_px.x<<'\n';
 }
 }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;} }
