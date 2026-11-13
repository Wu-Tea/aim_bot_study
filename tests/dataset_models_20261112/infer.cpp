// Offline raw detection comparison. No selector, capture, controller or config I/O.
#include "vision_native/tensorrt_engine.h"
#include <cuda_runtime.h>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <vector>
#include <stdexcept>

void check(cudaError_t e) { if(e!=cudaSuccess) throw std::runtime_error(cudaGetErrorString(e)); }
struct Array { cudaArray_t data=nullptr; ~Array(){if(data)cudaFreeArray(data);} };
int main(int argc,char**argv) {try {
    if(argc!=4 && argc!=5) throw std::runtime_error("model.engine frames.bgra output.jsonl [confidence]; fixed 640x512 BGRA, 40 warmup calls");
    const float confidence=argc==5?std::stof(argv[4]):.01f;
    if(!(confidence>=0 && confidence<=1))throw std::runtime_error("invalid confidence");
    constexpr int w=640,h=512; constexpr size_t bytes=w*h*4;
    std::ifstream input(argv[2],std::ios::binary|std::ios::ate);
    if(!input || input.tellg()<=0 || size_t(input.tellg())%bytes)throw std::runtime_error("invalid frame file");
    input.seekg(0);
    std::ofstream out(argv[3]);out.exceptions(std::ios::failbit|std::ios::badbit);out<<std::setprecision(9);
    vision_native::TensorRTEngine engine(argv[1]);
    if(engine.input_width()!=480 || engine.input_height()!=384)throw std::runtime_error("expected 480x384 engine");
    Array array;auto desc=cudaCreateChannelDesc<uchar4>();check(cudaMallocArray(&array.data,&desc,w,h));
    std::vector<unsigned char> pixels(bytes);
    input.read(reinterpret_cast<char*>(pixels.data()),bytes);
    check(cudaMemcpy2DToArray(array.data,0,0,pixels.data(),w*4,w*4,h,cudaMemcpyHostToDevice));
    for(int i=0;i<40;++i)engine.infer_bgra_array(array.data,w,h,confidence);
    input.seekg(0);size_t f=0;
    while(input.read(reinterpret_cast<char*>(pixels.data()),bytes)) {
        // Offline disk/decode/upload are excluded: live capture is already GPU resident.
        check(cudaMemcpy2DToArray(array.data,0,0,pixels.data(),w*4,w*4,h,cudaMemcpyHostToDevice));
        const auto start=std::chrono::steady_clock::now();
        auto batch=engine.infer_bgra_array(array.data,w,h,confidence);
        const double wall=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
        out<<"{\"frame\":"<<f++<<",\"wall_ms\":"<<wall<<",\"preprocess_ms\":"<<batch.preprocess_ms
           <<",\"infer_ms\":"<<batch.infer_ms<<",\"decode_ms\":"<<batch.decode_ms<<",\"output_wait_ms\":"<<batch.output_wait_ms
           <<",\"preprocess_mode\":\""<<vision_native::preprocess_mode_name(batch.preprocess_mode)<<"\",\"boxes\":[";
        bool comma=false;for(const auto& d:batch.detections) {
            if(comma)out<<',';comma=true;
            out<<'['<<d.x1<<','<<d.y1<<','<<d.x2<<','<<d.y2<<','<<d.conf<<','<<d.class_id<<']';
        }out<<"]}\n";
    }
    if(!input.eof() || input.gcount()!=0)throw std::runtime_error("partial read");
    std::cout<<"frames="<<f<<'\n';
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
