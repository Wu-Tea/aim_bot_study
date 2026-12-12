#include "orbit_measurement.h"
#include "controller_native/virtual_gamepad.h"
#include "vision_native/dxgi_capture.h"
#include <windows.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>

namespace runtime_app {
namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

void check_cancel() {
    DWORD available=0;
    if ((GetAsyncKeyState(VK_ESCAPE)&0x8000) ||
        !PeekNamedPipe(GetStdHandle(STD_INPUT_HANDLE),nullptr,0,nullptr,&available,nullptr))
        throw std::runtime_error("orbit_cancelled");
}

std::pair<int,int> output_for(HWND window) {
    const auto monitor=MonitorFromWindow(window,MONITOR_DEFAULTTONULL);
    Microsoft::WRL::ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) throw std::runtime_error("orbit_display");
    for (UINT a=0;;++a) {
        Microsoft::WRL::ComPtr<IDXGIAdapter1> adapter;
        if (factory->EnumAdapters1(a,&adapter)!=S_OK) break;
        for (UINT o=0;;++o) {
            Microsoft::WRL::ComPtr<IDXGIOutput> output;
            if (adapter->EnumOutputs(o,&output)!=S_OK) break;
            DXGI_OUTPUT_DESC desc{};
            if (SUCCEEDED(output->GetDesc(&desc)) && desc.Monitor==monitor) return {int(a),int(o)};
        }
    }
    throw std::runtime_error("orbit_display");
}

struct CalibrationPad {
    controller_native::VirtualGamepad device;
    ~CalibrationPad() { device.update({}); }
    void send(bool ads,bool turn) {
        controller_native::GamepadOutputState state{};
        state.right_x=turn ? 1.f : 0.f;
        state.left_trigger=ads ? 1.f : 0.f;
        if (!device.update(state).delivered) throw std::runtime_error("orbit_device");
    }
};

orbit::Frame sample_frame(const std::vector<std::uint8_t>& bgra) {
    constexpr int scale=6, stride=orbit::width*scale;
    orbit::Frame result{};
    for (int y=0;y<orbit::height;++y) for (int x=0;x<orbit::width;++x) {
        int sum=0;
        for (int dy=1;dy<scale;dy+=2) for (int dx=1;dx<scale;dx+=2) {
            const auto* p=&bgra[4*((y*scale+dy)*stride+x*scale+dx)];
            sum+=p[0]+2*p[1]+p[2];
        }
        result[y*orbit::width+x]=static_cast<unsigned char>(sum/36);
    }
    return result;
}
}

int measure_orbit(const std::string& mode,const std::string& axis,double fov,double ratio) {
    if ((mode!="hip" && mode!="ads") || (axis!="horizontal" && axis!="vertical") ||
        !std::isfinite(fov) || fov<=0 || fov>=180 || !std::isfinite(ratio) || ratio<=0)
        throw std::runtime_error("orbit_inputs");
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    check_cancel();
    const auto launcher=GetForegroundWindow();
    CalibrationPad pad;
    pad.send(false,false);
    const auto ready=Clock::now()+5s;
    while (Clock::now()<ready) { check_cancel(); std::this_thread::sleep_for(20ms); }
    const auto game=GetForegroundWindow();
    if (!game || game==launcher || game==GetShellWindow() || game==GetDesktopWindow() || IsIconic(game))
        throw std::runtime_error("orbit_focus");
    const auto [adapter,output]=output_for(game);
    vision_native::DxgiRoiCapture capture(orbit::width*6,orbit::height*6,adapter,output,12);
    RECT client{};
    POINT origin{};
    if (!GetClientRect(game,&client) || !ClientToScreen(game,&origin) ||
        std::abs(origin.x-capture.output_left())>2 || std::abs(origin.y-capture.output_top())>2 ||
        std::abs(client.right-capture.output_width())>2 || std::abs(client.bottom-capture.output_height())>2)
        throw std::runtime_error("orbit_fullscreen");
    const double focal=orbit::focal_pixels(axis=="horizontal" ? client.right : client.bottom,fov);
    orbit::Measurement measurement(focal,6,ratio);
    const auto start=Clock::now();
    while (Clock::now()-start<35s) {
        check_cancel();
        if (GetForegroundWindow()!=game) throw std::runtime_error("orbit_focus");
        const auto age=Clock::now()-start;
        pad.send(mode=="ads",age>=1s);
        const auto frame=capture.grab();
        if (age<2s || !frame.updated || !frame.source_present_available || frame.source_present_qpc_frequency<=0) continue;
        const double time=double(frame.source_present_qpc)/double(frame.source_present_qpc_frequency);
        const auto result=measurement.observe(sample_frame(capture.readback_bgra()),time);
        if (result) {
            pad.send(false,false);
            if (result->horizontal<80 || result->vertical<80 || !std::isfinite(result->horizontal) || !std::isfinite(result->vertical))
                throw std::runtime_error("orbit_range");
            std::cout<<std::setprecision(12)<<"{\"seconds\":"<<result->seconds
                <<",\"horizontal\":"<<result->horizontal<<",\"vertical\":"<<result->vertical
                <<",\"width\":"<<client.right<<",\"height\":"<<client.bottom<<"}\n";
            return 0;
        }
    }
    throw std::runtime_error("orbit_timeout");
}
} // namespace runtime_app
