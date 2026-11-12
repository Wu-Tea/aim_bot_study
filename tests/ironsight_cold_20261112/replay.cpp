// Diagnostic only: recorded detections and nearest decoded SDR pixels. No GPU,
// game capture, controller device, user configuration changes, or output.
#include "vision_native/target_selector.h"
#include <fcntl.h>
#include <io.h>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <vector>
template<class T> void read(T& v) {
    std::cin.read(reinterpret_cast<char*>(&v),sizeof(v));
    if(!std::cin) throw std::runtime_error("truncated replay");
}
int main(int argc,char**argv) { try {
    if(argc!=2) throw std::runtime_error("output.csv");
    _setmode(_fileno(stdin),_O_BINARY);
    vision_native::VisionTargetSelector selector(640,512,150,true,.35f,.65f);
    selector.set_cue_identity_enabled(true);
    std::vector<unsigned char> pixels(640*512*4);
    std::ofstream out(argv[1]);out<<std::setprecision(9);
    out<<"frame,ns,target,x,y,source,generation,fire,selected,reason,us\n";
    while(std::cin.peek()!=EOF) {
        vision_native::DetectionBatch batch;unsigned count;
        read(batch.frame_id);read(batch.captured_at_ns);read(count);
        if(count>1000) throw std::runtime_error("bad count");
        for(unsigned i=0;i<count;++i) {
            vision_native::Detection d;
            read(d.x1);read(d.y1);read(d.x2);read(d.y2);read(d.conf);
            batch.detections.push_back(d);
        }
        std::cin.read(reinterpret_cast<char*>(pixels.data()),pixels.size());
        if(!std::cin) throw std::runtime_error("truncated pixels");
        const auto start=std::chrono::steady_clock::now();
        const auto r=selector.select_with_frame(batch,{pixels.data(),640,512,2560,0,0,640,512,vision_native::PixelFormat::BGRA8});
        const double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
        out<<batch.frame_id<<','<<batch.captured_at_ns<<','<<r.has_target<<','<<r.target_x<<','<<r.target_y<<','
           <<r.target_source<<','<<r.selector_target_generation<<','<<r.fire_authority<<','
           <<r.has_selected_detection<<','<<r.selection_diagnostics.cue_reason<<','<<us<<'\n';
    }
    return 0;
} catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;} }
