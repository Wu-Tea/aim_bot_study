// Offline timing of a deliberately unvalidated color/neck proposal.
// Not linked into production. Reuses the exact production palette matcher.
#include "pipeline_contract/marker_palette.h"
#include <array>
#include <chrono>
#include <fstream>
#include <iostream>
#include <vector>
#include <cstdint>
#include <iomanip>
struct Patch {uint32_t w=0,h=0;std::vector<uint8_t> rgb;};
struct Proposal {int reason=0;float x=0,y=0;};
__declspec(noinline) Proposal propose(const Patch& p,const pipeline_contract::MarkerColorBand& band) {
    std::array<int,512> widths{},counts{},sumxs{};
    int top=-1,valid=0;
    for(uint32_t y=0;y<p.h;++y){
        int lo=int(p.w),hi=-1;
        for(uint32_t x=0;x<p.w;++x){
            const auto* rgb=&p.rgb[(y*p.w+x)*3];
            if(band.matches(rgb[0],rgb[1],rgb[2])){
                lo=std::min(lo,int(x));hi=int(x);++counts[y];sumxs[y]+=int(x);
            }
        }
        if(counts[y]>=2){widths[y]=hi-lo+1;if(widths[y]>=3){if(top<0)top=int(y);++valid;}}
    }
    if(valid<4)return {1};
    int peak=0,peak_y=top;
    for(int y=top;y+1<int(p.h);++y){
        if(widths[y]>peak){peak=widths[y];peak_y=y;}
        if(y-top>=4 && y>peak_y && peak>=4 && widths[y]<=.65f*peak && widths[y+1]<=.65f*peak){
            const float ratio=float(peak)/std::max(1,y-top);
            if(ratio<.5f || ratio>2.f)return {2};
            int count=0,sx=0,sy=0;
            for(int row=top;row<y;++row){count+=counts[row];sx+=sumxs[row];sy+=row*counts[row];}
            if(count<8)return {3};
            return {0,float(sx)/count,float(sy)/count};
        }
    }
    return {4};
}
int main(int argc,char**argv){
    if(argc!=2)return 1;
    std::ifstream f(argv[1],std::ios::binary);std::vector<Patch> patches;
    while(true){Patch p;if(!f.read(reinterpret_cast<char*>(&p.w),4))break;
        f.read(reinterpret_cast<char*>(&p.h),4);if(!f||p.w>640||p.h>512)return 2;
        p.rgb.resize(p.w*p.h*3);if(!f.read(reinterpret_cast<char*>(p.rgb.data()),p.rgb.size()))return 3;
        patches.push_back(std::move(p));}
    const auto band=pipeline_contract::MarkerPalette::from_hex("#D21C3B","#0097CF").enemy;
    volatile float sink=0;std::cout<<std::setprecision(9);
    for(int round=0;round<3;++round){
        std::vector<double> us;std::array<int,5> reasons{};
        for(const auto&p:patches){auto q=propose(p,band);++reasons[q.reason];
            const auto begin=std::chrono::steady_clock::now();
            for(int k=0;k<128;++k){auto r=propose(p,band);sink=sink+r.x+r.y+r.reason;}
            us.push_back(std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-begin).count()/128);
        }
        std::sort(us.begin(),us.end());double sum=0;for(double x:us)sum+=x;
        std::cout<<"{\"round\":"<<round<<",\"patches\":"<<patches.size()<<",\"mean_us\":"<<sum/us.size()<<",\"p50_us\":"<<us[us.size()/2]<<",\"p95_us\":"<<us[size_t(us.size()*.95)]<<",\"reason_counts\":[";
        for(int i=0;i<5;++i)std::cout<<(i?",":"")<<reasons[i];std::cout<<"]}\n";
    }
    return sink<0?4:0;
}
