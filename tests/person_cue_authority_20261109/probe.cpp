#include "vision_native/target_selector.h"
#include <algorithm>
#include <cmath>
#include <iostream>
int main() {
 using namespace vision_native;
 std::cout<<"frame,has_target,person,target_y,cue_y,source,reason,generation\n";
 VisionTargetSelector s(640,512,190,true,.35f,.65f);s.set_cue_identity_enabled(true);
 DetectionBatch b;b.captured_at_ns=1000000000;
 std::vector<unsigned char> pixels(640*512*4);
 int failures=0;
 for(int frame=0;frame<40;++frame) {
  b.captured_at_ns+=10000000;b.detections.clear();std::fill(pixels.begin(),pixels.end(),0);
  Detection d;d.x1=295;d.x2=345;d.y1=200;d.y2=300;d.conf=.95f;b.detections.push_back(d);
  const int cy=185+std::min(65,frame*2);
  for(int y=-5;y<=5;++y)for(int x=-5;x<=5;++x)if(x*x+y*y>=9&&x*x+y*y<=25) {
   auto* p=&pixels[((cy+y)*640+320+x)*4];p[0]=p[2]=255;
  }
  const auto r=s.select_with_frame(b,{pixels.data(),640,512,2560,0,0,640,512,PixelFormat::BGRA8});
  failures+=!r.has_selected_detection||std::abs(r.target_y-235)>.001f;
  std::cout<<frame<<','<<r.has_target<<','<<r.has_selected_detection<<','<<r.target_y<<','<<cy<<','
   <<r.target_source<<','<<r.selection_diagnostics.cue_reason<<','<<r.selector_target_generation<<'\n';
 }
 std::cerr<<"fresh stationary person disturbed frames="<<failures<<'\n';
 return failures?1:0;
}
