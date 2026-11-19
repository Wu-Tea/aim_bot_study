#ifdef PULSE_BASELINE
#include "manual_relay_before.h"
#else
#include "runtime_app/relay_delivery_feedback.h"
#endif
#include "controller_native/incident_fixture_support.h"
#include <Windows.h>
#include <algorithm>
#include <iostream>
#include <vector>
#include <chrono>
using Clock=std::chrono::steady_clock;
int main(){
 using namespace controller_native;
 runtime_app::HighResolutionTimerPeriod timer(1);
 runtime_app::ManualRelay relay([]{return incident_fixture::ads_input();},[](const GamepadOutputState&o){
  VirtualGamepadUpdateResult r;r.delivered=true;r.delivered_right_x=o.right_x;r.delivered_right_y=o.right_y;
  r.submitted_at_seconds=std::chrono::duration<double>(Clock::now().time_since_epoch()).count();return r;
 },1000,{});
 auto cfg=incident_fixture::base_config(40,180);double now=10;NativeGamepadController c(cfg,&now);
 relay.start();std::uint64_t after=0;std::vector<double> feedback,submission;unsigned rejects=0;
 for(int i=0;i<2000;++i){
  auto sample=relay.wait_next(after);after=sample.sequence;
#ifndef PULSE_BASELINE
  runtime_app::apply_relay_deliveries(c,relay.take_deliveries());
#endif
  GamepadOutputState output;output.right_x=-.3f;output.left_trigger=1;
  const auto start=Clock::now();
#ifdef PULSE_BASELINE
  auto receipt=relay.submit(output,sample,0,{});
#else
  auto receipt=relay.submit(output,sample,0);
#endif
  const auto sent=Clock::now();
#ifdef PULSE_BASELINE
  if(receipt.continuity_broken)c.invalidate_delivery_history();
  c.observe_delivered_output(output,receipt.output.delivered,receipt.output.submitted_at_seconds);
#else
  runtime_app::apply_relay_deliveries(c,relay.take_deliveries());
#endif
  const auto end=Clock::now();rejects+=!receipt.request_accepted;
  submission.push_back(std::chrono::duration<double,std::micro>(sent-start).count());
  feedback.push_back(std::chrono::duration<double,std::micro>(end-sent).count());
 }
 relay.stop();std::sort(feedback.begin(),feedback.end());std::sort(submission.begin(),submission.end());
 std::cout<<"{\"samples\":2000,\"rejected\":"<<rejects<<",\"feedback_median_us\":"<<feedback[1000]<<",\"feedback_p95_us\":"<<feedback[1900]
  <<",\"submit_median_us\":"<<submission[1000]<<",\"submit_p95_us\":"<<submission[1900]<<"}\n";
}
