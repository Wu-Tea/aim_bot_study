#include "controller_native/incident_fixture_support.h"
#include "controller_native/output_composer.h"
#include "controller_native/runtime_config.h"
#include <fstream>
#include <sstream>
#include <iostream>
#include <iomanip>
#include <vector>
using namespace controller_native;
struct Row {double capture,ready;unsigned long long frame,generation;int has;float x,y,w,h,conf,ax,ay,score;};
int main(int argc,char**argv){try {
 if(argc!=5)throw std::runtime_error("input.csv config output.csv legacy");
 std::ifstream f(argv[1]);std::string line;std::getline(f,line);std::vector<Row> rows;
 while(std::getline(f,line)){for(auto&c:line)if(c==',')c=' ';std::istringstream s(line);Row r;s>>r.capture>>r.ready>>r.frame>>r.generation>>r.has>>r.x>>r.y>>r.w>>r.h>>r.conf>>r.ax>>r.ay>>r.score;rows.push_back(r);}
 auto cfg=load_runtime_config(argv[2]).gamepad;double now=20;
 NativeGamepadController c(cfg,&now);OutputComposer composer(cfg.output_transfer);size_t index=0;
 bool legacy=std::stoi(argv[4])!=0;std::ofstream out(argv[3]);out<<std::setprecision(9)<<"wall,id,has,error,out,motion,valid,source,desired\n";
 for(int tick=0;tick<3500;++tick){now=20+tick*.001;
  while(index<rows.size()&&rows[index].ready<=now){const auto&r=rows[index++];
   incident_fixture::TargetSpec target;target.observation_id=(r.frame<<32)|1;target.selector_generation=r.generation;target.body_width=r.w;target.body_height=r.h;target.aim_height_ratio=.2f;target.confidence=r.conf;
   auto s=incident_fixture::observed_snapshot(target,r.frame,r.capture,r.x,r.y);
   s.ready_time_seconds=r.ready;
   if(!r.has){s.candidates.clear();s.selected_observation_id=0;s.state.has_target=false;s.state.aim_authority=false;s.state.fire_authority=false;}
   else {s.candidates[0].has_motion_anchor=r.score>0;s.candidates[0].motion_anchor_score=r.score;s.candidates[0].motion_anchor_px={r.ax,r.ay};}
   c.submit_vision_snapshot(s);
  }
  auto physical=incident_fixture::ads_input(-.0117798f,.0274658f);physical.left_trigger=now>=20.784?1:0;
  c.begin_tick(physical,tick+1);auto frame=c.resolve_control_frame();composer.compose(frame);auto o=*composer.finalized_output();c.observe_composed_output(o);
  if(tick==1789){o.right_x=physical.right_x;o.right_y=physical.right_y;
   if(legacy)c.invalidate_delivery_history();
#ifndef PULSE_BASELINE
   else c.observe_delivered_output(o,true,now,true);
#endif
  } else c.observe_delivered_output(o,true,now);
  const auto&p=c.last_target_plan();const auto&d=c.last_output_components();
  out<<now<<','<<p.target_id<<','<<(p.target_id!=0)<<','<<p.error_px.x<<','<<o.right_x<<','<<d.bodylock_motion_stick.x<<','<<p.bodylock_target_motion_valid<<','<<p.source_aim_px.x<<','<<p.aim_px.x<<'\n';
 }
 }catch(const std::exception&e){std::cerr<<e.what();return 1;}}
